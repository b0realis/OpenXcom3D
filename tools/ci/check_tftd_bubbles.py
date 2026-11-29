#!/usr/bin/env python3
"""Exercise production firing branches with controlled weapons and rendering services.

The native check_iso_display.py test covers the real rules, emitter and particle renderer.
This check covers the held flash, room light, recoil and fire-particle routing at a shot's
birth, including dual wield and rounds that land between rendered frames.
"""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
shots = (root / "src/FirstPerson/FirstPersonViewShots.cpp").read_text()
held = (root / "src/FirstPerson/FirstPersonModeWeaponInHand.cpp").read_text()
held = held[held.index("\tif (_view->getOwnShotTick() != _heldShotSeen)"):held.index("\t// The recoil kick (full at 4 degrees")]

def between(text, start, end):
    at = text.index(start)
    return text[at:text.index(end, at)]

main = between(shots, "\t\tconst RuleItem *weaponRules = projectile->getWeapon()", "\n\t}\n}\n").replace("projectile->", "partner->")
partner = between(shots, "\t\t\tconst bool flying = flyingShot(_partnerShotAmmo", "\n\t\t}\n\t\t_lastPartnerShot")
fast = between(shots, "\tconst Uint32 now = SDL_GetTicks();\n\t(fromOffHand ? _partnerShotTick", "\n}\n")

gas = between(shots, "static bool gasMuzzle(", "\n\n/**")

program = r'''
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
using Uint8=unsigned char; using Uint32=unsigned int;
Uint32 SDL_GetTicks(){return 1000;}
namespace Options { bool fpsMuzzleFlash=true; }
enum { BT_FIREARM, TRAIL_BEAM, TRAIL_PLASMA, TRAIL_PLAIN };
constexpr float TrajectorySkip=4;
struct RuleItem {
 int bubbles=0; bool flying=false; int muzzleBubbles=0; bool muzzleGasJet=false;
 RuleItem(int n=0,bool f=false):bubbles(n),flying(f),muzzleBubbles(n),muzzleGasJet(n==162){}
 int getPower()const{return 44;} const RuleItem *getType()const{return this;}
};
struct Table { const RuleItem *getItemLook(const RuleItem *w)const{return w;} };
struct Mod { Table getFirstPerson()const{return {};} };
struct SavedBattleGame { int depth=1; Mod mod; int getDepth()const{return depth;} const Mod *getMod()const{return &mod;} };
''' + gas + r'''

struct Item { RuleItem rules; const RuleItem *getRules()const{return &rules;} };
struct Projectile { Item weapon; Item *getWeapon(){return &weapon;} };
struct Position { float x=40,y=8,z=12; };
struct Shot { Position end; const RuleItem *weapon,*ammo; bool partner; };
struct P {
 enum { GLOW,LIT,EFFECT };
 struct Particle {float pos[3],vel[3],age,life,gravity,drag;Uint8 color,size;int kind,group;};
};
struct Particles {
 int fire=0,smoke=0;
 float random(float a,float b){return (a+b)/2;}
 void add(P::Particle){++fire;}
 void burst(const float*,int n,int,int,const Uint8*,int,int,int,float,int,float,float,float,int){smoke+=n;}
};
struct View {
 SavedBattleGame saved; SavedBattleGame *_save=&saved;
 int bubbleCalls=0,bubbles=0; float _recoilKick=0,shake=0;
 Uint32 _muzzleFlashTick=0,_ownShotTick=0,_partnerShotTick=1000;
 const RuleItem *_ownShotAmmo=nullptr,*_partnerShotAmmo=nullptr;
 float _muzzleFlashPos[3]{}; bool _particlesOn=true;
 struct {Uint8 fire[2]{32,33},smoke=48;} _colors;
 Particles _particles;
 int _shotTrail=TRAIL_PLAIN;
 int muzzleBubbleCount(const RuleItem *w){return w ? w->bubbles : 0;}
 bool flyingShot(const RuleItem*,const RuleItem *w){return w && w->flying;}
 bool spawnMuzzleBubbles(const RuleItem *w,const float*,const float*){
   ++bubbleCalls; bubbles+=muzzleBubbleCount(w);return muzzleBubbleCount(w)>0;
 }
 void addShake(float v){shake=std::max(shake,v);}
 Uint32 getOwnShotTick(){return 1000;} Uint32 getPartnerShotTick(){return 1000;}
 const RuleItem *getOwnShotAmmo(){return _ownShotAmmo;}
 const RuleItem *getPartnerShotAmmo(){return _partnerShotAmmo;}
 void visible(Projectile *partner, bool ownShot, bool muzzleValid, Item *ammo){
   const float origin[3]={8,8,12}; Position firedFrom{},current{},landsAt{};
''' + main + r'''
 }
 void paired(Projectile *partner){
   const float origin[3]={8,8,12}; Position landsAt{}; const float power=44;
''' + partner + r'''
 }
 void fast(const Shot &shot,bool fromOffHand){
   float from[3]={8,8,12}; const int trail=TRAIL_PLAIN;
''' + fast + r'''
 }
};
struct Mode {
 View *_view; Uint32 _heldShotSeen=0,_offHandShotSeen=0;
 Uint32 _muzzleFlashUntil=2000,_offHandFlashUntil=2000;
 int _muzzleFlash=0,_offHandFlash=0;
 int muzzleFlashFor(Item*,const RuleItem*){return 7;}
 void held(Item *weapon,Item *otherWeapon){
  const int battleType=BT_FIREARM;const Uint32 now=SDL_GetTicks();
''' + held + r'''
 }
};
void require(bool b,const char *message){if(!b)throw std::runtime_error(message);}
int main(){try {
 RuleItem cannon(162); SavedBattleGame depthCheck;
 for(int depth:{0,1,2,3}) { depthCheck.depth=depth; require(gasMuzzle(&depthCheck,&cannon)==(depth>0),"Gas kick has wrong depth routing"); }
 require(!gasMuzzle(nullptr,&cannon)&&!gasMuzzle(&depthCheck,nullptr),"Gas kick accepts missing save/weapon");
 cannon.muzzleBubbles=0;require(!gasMuzzle(&depthCheck,&cannon),"Disabled bubbles kept gas kick");
 cannon.muzzleBubbles=162;cannon.muzzleGasJet=false;require(!gasMuzzle(&depthCheck,&cannon),"Disabled gas jet kept gas kick");
 for(int count:{0,18,162}) for(bool flying:{false,true}) {
  Projectile shot;shot.weapon.rules={count,flying}; Item ammo;
  for(bool own:{false,true}) for(bool muzzle:{false,true}) for(bool flash:{false,true}) {
   Options::fpsMuzzleFlash=flash; View v; v.visible(&shot,own,muzzle,&ammo);
   require(v.bubbleCalls==1 && v.bubbles==count,"Visible shot lost/duplicated bubble route");
   require((v._muzzleFlashTick!=0)==(!count&&!flying),"Visible shot has wrong room light");
   if(count)require(v._particles.fire==0&&v._particles.smoke==0,"Bubble shot also emitted muzzle fire/smoke");
   else require(v._particles.fire==(flash&&!(own&&muzzle)?12:0),"Ordinary flash changed");
   require((v._recoilKick>0)==own,"Visible shot recoil changed");
   const float kick=own?(2.0f*(flying?0.3f:1.0f)+(count==162?1.5f:0.0f)):0;
   require(std::abs(v._recoilKick-kick)<0.001f,"Visible gas pressure kick missing or given to another shooter");
   require(std::abs(v.shake-(own?(0.25f+0.1f*(flying?0.3f:1.0f)+(count==162?0.3f:0.0f)):0))<0.001f,"Visible gas shake wrong");
  }
  View p;p.paired(&shot);
  require(p.bubbleCalls==1 && p.bubbles==count && p._recoilKick>0,"Dual wield emission/recoil failed");
  require(std::abs(p._recoilKick-(44.0f/30*(flying?0.3f:1.0f)+(count==162?1.5f:0.0f)))<0.001f,"Dual-wield gas pressure kick differs");
  require(std::abs(p.shake-(count==162?0.65f:0.0f))<0.001f,"Dual-wield gas shake differs");
  require((p._muzzleFlashTick!=0)==(!count&&!flying),"Dual wield has wrong room light");
  for(bool off:{false,true}) for(bool paired:{false,true}) {
   View v; Shot landed{{},shot.weapon.getRules(),ammo.getRules(),paired};v.fast(landed,off);
   require(v.bubbleCalls==1&&v.bubbles==count&&v._recoilKick>0,"Fast shot emission/recoil failed");
   require((v._muzzleFlashTick!=0)==(!count&&!flying),"Fast shot has wrong room light");
   const float kick=(paired?44.0f/30:2.0f)*(flying?0.3f:1.0f)+(count==162?1.5f:0.0f);
   require(std::abs(v._recoilKick-kick)<0.001f,"Fast gas pressure kick differs from visible shot");
   v._recoilKick=5.9f;v.fast(landed,off);require(v._recoilKick<=6.0f,"Repeated shots exceed recoil cap");
   require((off?v._partnerShotTick:v._ownShotTick)==1000,"Fast shot failed to signal held weapon");
  }
  View v;Mode m{&v};m.held(&shot.weapon,&shot.weapon);
  require(m._muzzleFlashUntil==(!count&&!flying?1080u:0u)
   &&m._offHandFlashUntil==m._muzzleFlashUntil,"Held main/offhand retained fire or stale flash");
 }
 std::cout<<"TFTD_BUBBLE_ROUTING_OK: visible/fast/dual-wield shots; held flashes and room light; recoil; ordinary weapons\n";
}catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}}
'''
with tempfile.TemporaryDirectory(prefix="tftd-bubbles-") as tmp:
    source, binary = Path(tmp) / "test.cpp", Path(tmp) / "test"
    source.write_text(program)
    compiler = shlex.split(os.environ.get("CXX", "c++"))
    subprocess.run([*compiler, "-std=c++17", "-fsanitize=undefined", "-fno-sanitize-recover=all",
                    str(source), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
