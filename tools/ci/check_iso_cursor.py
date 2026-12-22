#!/usr/bin/env python3
"""Check production cursor routing, colours and pulse without original artwork.

Extracts the real cursor and colour helpers; substitutes the map, sprites and draw
calls. Native rasterization and GPU presentation are covered by check_iso_display.py.
"""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
source = (root / "src/FirstPerson/FirstPersonView.cpp").read_text()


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
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>
using Uint8=unsigned char; using Uint32=unsigned;
constexpr double Pi=3.14159265358979323846;
constexpr int FACTION_PLAYER=0, GroundTop=2;
enum CursorType { CT_NONE, CT_NORMAL, CT_AIM, CT_THROW, CT_PSI, CT_WAYPOINT };
struct SDL_Color { Uint8 r=0,g=0,b=0; };
Uint32 ticks=0; Uint32 SDL_GetTicks(){return ticks;}
namespace Options { bool oxceShowBurningAsWounded=true,fpsIsoEmptyCursor=true; }
struct Element { int color=0; };
struct RuleInterface {
 std::map<std::string,Element> elements;
 const Element *getElementOptional(const char *id)const{auto i=elements.find(id);return i==elements.end()?nullptr:&i->second;}
};
struct BattleUnit {
 int faction=0,health=40,stun=0,wounds=0,fire=0;
 bool out=false,indicators=true,visible=true;
 int getFaction()const{return faction;} bool isOut()const{return out;}
 bool indicatorsAreEnabled()const{return indicators;} int getHealth()const{return health;}
 int getStunlevel()const{return stun;} int getFatalWounds()const{return wounds;}
 int getFire()const{return fire;} bool getVisible()const{return visible;}
};
struct Position {int x=0,y=0,z=0;Position()=default;Position(int a,int b,int c):x(a),y(b),z(c){} };
struct Surface {int id;Uint8 pixel;};
template<class T> struct SurfaceRaw {
 const Surface *s; explicit SurfaceRaw(const Surface *p):s(p){}
 int getWidth()const{return 1;}int getHeight()const{return 1;}int getPitch()const{return 1;}
 const Uint8 *getBuffer()const{return &s->pixel;}
};
struct SurfaceSet {
 Surface frames[17];SurfaceSet(){for(int i=0;i<17;++i)frames[i]={i,Uint8(i==2||i==5?157:i==1||i==4?144:9)};}
 Surface *getFrame(int n){return n>=0&&n<17?&frames[n]:nullptr;}
};
struct Mod {
 SurfaceSet frames;RuleInterface hud;
 SurfaceSet *getSurfaceSet(const char*){return &frames;}
 const RuleInterface *getInterface(const char*,bool){return &hud;}
};
struct Game {Mod mod;Mod *getMod(){return &mod;}};
struct Camera {int level=0;int getViewLevel(){return level;}};
struct Map {
 CursorType cursor=CT_NORMAL;Camera camera;int size=1,anim=0;Position selected{1,1,0};
 CursorType getCursorType(){return cursor;}void getSelectorPosition(Position *p){*p=selected;}
 int getCursorSize(){return size;}int getAnimFrame(){return anim;}Camera *getCamera(){return &camera;}
};
struct BattlescapeState {bool over=false;bool getMouseOverIcons(){return over;}};
enum TilePart {O_FLOOR,O_OBJECT};
enum MovementType {MT_WALK};
namespace Pathfinding {constexpr int INVALID_MOVE_COST=255;}
struct Save;
struct Tile {
 BattleUnit *unit=nullptr; int terrain=0,cost[2]={4,0}; bool known=true,air=false,ladder=false;
 BattleUnit *getUnit()const{return unit;}int getTerrainLevel()const{return terrain;}
 bool isDiscovered(TilePart)const{return known;}bool hasNoFloor(Save*)const{return air;}
 bool hasLadder()const{return ladder;}int getTUCost(TilePart part,MovementType)const{return cost[part];}
};
struct Save {
 Tile tiles[32];BattlescapeState state;bool debug=false;
 int getMapSizeX(){return 4;}int getMapSizeY(){return 4;}int getMapSizeZ(){return 2;}
 bool getDebugMode(){return debug;}BattlescapeState *getBattleState(){return &state;}
 Tile *getTile(Position p){
  if(p.x<0||p.y<0||p.x>=4||p.y>=4||p.z<0||p.z>=2)throw std::runtime_error("off-map tile access");
  return &tiles[(p.z*4+p.y)*4+p.x];
 }
};
struct FirstPersonView {
 Map *_map;Save *_save;Game *_game;
 enum {IsoExtraLayer=1};int _isoExtras=IsoExtraLayer;double _isoTurn=0,_isoTilt=0;
 bool _iso=true,_isoTurned=false;float _isoVoxelShare=0,_isoZoomTotal=1;int _isoLowLevel=0;
 double _isoOffset[2]={0,0};struct {Uint8 hitbox[1]={40};} _colors;
 SDL_Color palette[256];
 struct Sprite {int frame;Uint8 tint;int rows;};struct Line {float a[3],b[3];Uint8 colour;int width;bool over;};
 std::vector<Sprite> sprites;std::vector<Line> lines;int signs=0,numbers=0;
 FirstPersonView(Map *m,Save *s,Game *g):_map(m),_save(s),_game(g){}
 SDL_Color *getPalette(){return palette;}
 double _isoCursorPixel[2]={10,12},_eye[3]={24,24,80},_forward[3]={-1,-1,-1};
 int getWidth()const{return 320;}int getHeight()const{return 200;}
 void rayDirectionThrough(double,double,double *dir)const{dir[0]=0;dir[1]=0;dir[2]=_forward[2];}
 bool isoPlaneTile(double,double,double,int&,int&)const;
 bool isoTileAt(double,double,int,int&,int&)const;
 void drawIsoCursor();
 void drawIsoMapSprite(const Surface *s,int,int,Uint32,int,bool,bool,Uint8 tint=0,int rows=0){sprites.push_back({s->id,tint,rows});}
 void drawLine3D(const float *a,const float *b,Uint8 c,int w,float,float,int,int,bool,bool over){
  Line l{{a[0],a[1],a[2]},{b[0],b[1],b[2]},c,w,over};lines.push_back(l);
 }
 void drawIsoCursorSign(CursorType type,Position,int,int,float,bool){
  if(type==CT_NORMAL)throw std::runtime_error("Detached corner symbol");
  ++signs;
 }
 void drawIsoCursorNumber(CursorType,Position,int,int){++numbers;}
 void clear(){sprites.clear();lines.clear();signs=0;numbers=0;}
};
void require(bool value,const char *why){if(!value)throw std::runtime_error(why);}
'''
for signature in ("bool FirstPersonView::isoPlaneTile(",
                  "bool FirstPersonView::isoTileAt(",
                  "static Uint8 isoFriendlyCursorColour(",
                  "static Uint8 isoCursorPulseColour(",
                  "void FirstPersonView::drawIsoCursor("):
    program += method(signature)
program += r'''
int main(){try{
 Map map;Save save;Game game;FirstPersonView view(&map,&save,&game);BattleUnit unit;
 auto &hud=game.mod.hud;
 view.palette[9]={255,27,27};view.palette[8]={0,0,0};
 for(int warningBase:{134,246}){
  hud.elements["woundedUnits"].color=warningBase;
  hud.elements["passingOutUnits"].color=warningBase==134?198:158;
  unit={};require(isoFriendlyCursorColour(&unit,&hud,40)==40,"Healthy ally not green");
  unit.wounds=1;require(isoFriendlyCursorColour(&unit,&hud,40)==warningBase,"Wound did not use game HUD colour");
  unit.stun=30;require(isoFriendlyCursorColour(&unit,&hud,40)==hud.elements["passingOutUnits"].color,"75% stun did not take priority");
  unit.stun=29;require(isoFriendlyCursorColour(&unit,&hud,40)==warningBase,"Stun threshold too low");
  unit.wounds=0;unit.fire=1;require(isoFriendlyCursorColour(&unit,&hud,40)==warningBase,"Burning warning ignored");
  Options::oxceShowBurningAsWounded=false;require(isoFriendlyCursorColour(&unit,&hud,40)==40,"Burning option ignored");
  Options::oxceShowBurningAsWounded=true;unit.indicators=false;
  require(isoFriendlyCursorColour(&unit,&hud,40)==40,"Disabled warning indicators still active");
  unit.indicators=true;require(isoFriendlyCursorColour(&unit,nullptr,40)==40,"Missing HUD fallback failed");
  unit.faction=1;require(!isoFriendlyCursorColour(&unit,&hud,40),"Hostile got friendly colour");
  unit.faction=0;unit.out=true;require(!isoFriendlyCursorColour(&unit,&hud,40),"Out unit got standing-unit cursor");
 }
 // Deliberately non-contiguous shades: neighbouring indices cannot safely be used as brightness.
 for(int i=0;i<3;++i){
  const int channel=i;SDL_Color p[256]={};
  Uint8 *full=&p[210].r,*mid=&p[65].r,*dim=&p[132].r;
  full[channel]=250;mid[channel]=175;dim[channel]=100;
  require(isoCursorPulseColour(p,210,0)==210,"Pulse peak lost its colour");
  require(isoCursorPulseColour(p,210,375)==65,"Pulse midpoint not 70% brightness");
  require(isoCursorPulseColour(p,210,750)==132,"Pulse trough not 40% brightness");
  require(isoCursorPulseColour(p,210,1500)==210,"Pulse period not 1.5 seconds");
  for(Uint32 t=0;t<1500;t+=15){auto c=p[isoCursorPulseColour(p,210,t)];require(c.r||c.g||c.b,"Pulse disappeared into black");}
 }
 view.palette[40]={90,230,110};unit={};
 auto draw=[&](){view.clear();view.drawIsoCursor();};
 auto *target=save.getTile(map.selected);
 auto corner=[&](){
  draw();
  return (view.sprites.empty()&&view.lines.size()==3) ||
   (view.lines.empty()&&view.sprites.size()==1&&view.sprites[0].frame==3&&view.sprites[0].rows==24);
 };
 auto box=[&](){
  draw();
  return (view.sprites.empty()&&view.lines.size()==24) ||
   (view.lines.empty()&&view.sprites.size()==2&&view.sprites[1].frame==3&&!view.sprites[1].rows);
 };
 for(bool rotated:{false,true}){
  view._iso=!rotated;view._isoTurned=rotated;view._isoTurn=rotated?45:0;
  for(bool effects:{false,true}){
   view._isoExtras=effects?FirstPersonView::IsoExtraLayer:0;
   // Reuse the same tile and view as the pointer crosses the edge of explored terrain.
   for(bool known:{false,true,false}){
    auto blocked=[&](){return known ? box() : corner();};
    *target={};target->known=known;
    require(box(),"Walkable floor changed with discovery");
    target->unit=&unit;unit.visible=false;require(box(),"Hidden occupant changed a walkable box");
    target->cost[O_OBJECT]=255;require(blocked(),"Blocked tile ignored discovery or revealed a hidden unit");
    unit.visible=true;require(box(),"Visible unit lost its box");target->unit=nullptr;
    target->cost[O_OBJECT]=0;target->cost[O_FLOOR]=255;require(blocked(),"Wrong cursor on a blocked floor");
    target->cost[O_FLOOR]=4;target->terrain=-24;require(blocked(),"Wrong cursor on full-height terrain");
    target->terrain=-8;require(box(),"Low walkable step lost its box");
    target->terrain=0;target->air=true;
    require(blocked(),"Wrong cursor in open air");
    save.debug=true;require(box(),"Revealed air lost its box");save.debug=false;
    target->ladder=true;require(box(),"Ladder lost its box");target->ladder=false;
    Options::fpsIsoEmptyCursor=false;require(box(),"Off did not restore the full cursor");
    Options::fpsIsoEmptyCursor=true;
    for(auto action:{CT_AIM,CT_THROW,CT_PSI,CT_WAYPOINT}){
     map.cursor=action;draw();require(view.signs||view.sprites.size()>=2,"Lost action cursor over empty space");
    }
    map.cursor=CT_NORMAL;
   }
   map.selected={-1,-1,0};view._eye[0]=-72;
   int x,y;require(!view.isoTileAt(10,12,0,x,y),"Off-map cursor produced a movement target");
   require(corner(),"Outside the map lost its corner");
   if(rotated)require(view.lines[1].a[0]==-65,"Outside cursor stuck to selection clamp");
   if(!rotated){
    map.selected={0,1,0};view._eye[0]=-8;
    require(corner(),"First negative tile snapped onto the map");
    view._eye[0]=8;require(box(),"First walkable column lost its box");
    map.selected={-1,-1,0};
   }
   view._forward[2]=0;draw();require(view.lines.empty()&&view.sprites.empty(),"Cursor appeared above horizon");
   view._forward[2]=-1;view._eye[0]=24;map.selected={1,1,0};
  }
 }
 view._isoExtras=FirstPersonView::IsoExtraLayer;
 // The three strokes must lie on the enabled full cuboid for every quadrant, zoom and slope.
 view._isoVoxelShare=1;
 for(double fx:{-1.,1.})for(double fy:{-1.,1.})for(int level:{0,1})for(int slope:{0,-8,-24}){
  view._forward[0]=fx;view._forward[1]=fy;view._isoZoomTotal=level?3:1;
  map.camera.level=level;view._isoLowLevel=level;
  auto *t=save.getTile({1,1,level});*t={};t->known=false;t->cost[O_OBJECT]=255;t->terrain=slope;
  Options::fpsIsoEmptyCursor=false;require(box(),"Expected reference box");const auto full=view.lines;
  Options::fpsIsoEmptyCursor=true;require(corner(),"Missing wire corner");
  float apex[]={fx<0?31.f:17.f,fy<0?31.f:17.f,level*24.f+GroundTop-slope+25};
  auto same=[](const float *a,const float *b){return std::equal(a,a+3,b);};
  for(int i=0;i<3;i++){
   auto &l=view.lines[i];require(l.colour==9&&l.width==view._isoZoomTotal,"Wrong corner colour or weight");
   require(same(i?l.a:l.b,apex),"Displaced apex");
   require(std::any_of(full.begin(),full.end(),[&](const auto &edge){
    if(!same(l.a,edge.a))return false;
    return i<2?same(l.b,edge.b):edge.b[0]==apex[0]&&edge.b[1]==apex[1]&&edge.b[2]<l.b[2]&&l.b[2]<apex[2];
   }),"Stroke departed from original edge");
  }
 }
 *target={};view._isoTurn=0;view._isoTurned=false;view._iso=true;view._isoZoomTotal=1;view._isoLowLevel=0;
 *save.getTile({1,1,1})={};save.getTile({1,1,1})->known=false;save.getTile({1,1,1})->air=true;
 require(corner(),"Lower floor box leaked through the compact cursor");
 save.getTile({1,1,1})->air=false;map.camera.level=0;
 map.size=2;target->known=false;target->air=true;draw();
 require(view.lines.size()==75,"Mixed 2x2 selection lost its footprint");
 map.size=1;target->known=true;target->air=false;
 for(bool art:{false,true}){
  view._isoVoxelShare=art?0:1;view._iso=true;draw();
  if(art){
   require(view.lines.empty()&&view.sprites.size()==2,"Original art lost its classic pixel cursor");
   require(view.sprites[0].frame==0&&view.sprites[1].frame==3,"Empty cursor differs from classic frames");
   require(!view.sprites[0].tint&&!view.sprites[1].tint,"Empty cursor colour altered");
  }else{
   require(view.sprites.empty()&&view.lines.size()==24,"3D art uses a low-resolution sprite at the original angle");
   for(auto l:view.lines)require(l.colour==9,"Original-angle wireframe has a black/different-colour edge");
   view._isoZoomTotal=3;draw();
   for(auto l:view.lines)require(l.width==3,"Display-resolution cursor did not scale its native lines");
   view._isoZoomTotal=1;
  }
  view._iso=false;draw();require(view.lines.size()==24,"Wireframe missing edges");
  for(auto l:view.lines)require(l.colour==9,"Red cuboid has a black/different-colour edge");
  save.getTile(map.selected)->terrain=-12;draw();
  float bottom=1e9f,top=-1e9f;
  for(auto l:view.lines){bottom=std::min({bottom,l.a[2],l.b[2]});top=std::max({top,l.a[2],l.b[2]});}
  require(top-bottom==25,"Slope changed cursor height");save.getTile(map.selected)->terrain=0;
  for(bool original:{false,true}){
   view._iso=original;save.getTile(map.selected)->unit=&unit;draw();
   for(auto s:view.sprites)require(s.tint==40,"Friendly classic cursor not tinted");
   for(auto l:view.lines)require(l.colour==40,"Friendly rotated cursor not tinted");
   unit.visible=false;draw();
   for(auto s:view.sprites)require(!s.tint,"Hidden ally leaked through cursor");
   for(auto l:view.lines)require(l.colour==9,"Hidden ally leaked through wireframe");unit.visible=true;
   for(auto action:{CT_AIM,CT_THROW,CT_PSI,CT_WAYPOINT}){
    map.cursor=action;draw();
    for(auto s:view.sprites)require(!s.tint,"Action cursor replaced with friendly tint");
    require(original&&art?view.sprites.size()>=2:view.signs==1,"Action symbol disappeared");
   }
   map.cursor=CT_NORMAL;save.getTile(map.selected)->unit=nullptr;
  }
 }
 view._iso=false;map.size=2;draw();require(view.lines.size()==96,"Large-unit cursor lost its 2x2 footprint");
 map.size=1;map.camera.level=1;draw();
 bool lower=false;for(auto l:view.lines){require(l.colour==9||l.colour==157,"Lower-level cursor shade corrupted");lower|=l.colour==157;
  require(l.colour!=157||!l.over,"Lower-level cursor drawn through the terrain over it (GitHub issue #283)");}
 require(lower,"Lower-level cursor missing");
 map.camera.level=0;
 // (turned, the map's number on its cursor is drawn by 3DIso, once; on the map's slant the map's overlay has it: GitHub issue #280)
 for(auto action:{CT_AIM,CT_THROW,CT_PSI,CT_WAYPOINT}){map.cursor=action;view._iso=false;view._isoTurned=true;draw();require(view.numbers==1,"Turned cursor lost the map's number");
  view._iso=true;view._isoTurned=false;draw();require(view.numbers==0,"The map's number drawn twice on its own slant");}
 map.cursor=CT_NORMAL;view._iso=false;view._isoTurned=true;draw();require(view.numbers==0,"A plain cursor got a number");view._isoTurned=false;
 map.cursor=CT_NONE;draw();require(view.lines.empty()&&view.sprites.empty(),"Disabled cursor rendered");
 map.cursor=CT_NORMAL;save.state.over=true;draw();require(view.lines.empty()&&view.sprites.empty(),"Cursor rendered over HUD");
 std::cout<<"ISO_CURSOR_OK: hidden rooms, solids, air, map edges, top corner alignment; native wireframe in 3D art at every angle; classic pixels in original art; red edges; HUD status/visibility; 1.5s pulse; actions; slopes; 2x2 and lower levels, hidden by what stands over them; the number turned\n";
}catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}}
'''
with tempfile.TemporaryDirectory(prefix="ox3d-iso-cursor-") as temp:
    cpp, binary = Path(temp) / "test.cpp", Path(temp) / "test"
    cpp.write_text(program)
    subprocess.run([*shlex.split(os.environ.get("CXX", "c++")), "-std=c++17",
                    "-fsanitize=undefined", "-fno-sanitize-recover=undefined",
                    str(cpp), "-o", str(binary)], check=True)
    env = dict(os.environ)
    env.pop("OXC3D_ISO3D_CURSOR", None)
    subprocess.run([str(binary)], env=env, check=True)
