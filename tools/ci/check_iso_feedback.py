#!/usr/bin/env python3
"""Check combat feedback routing independently of rendering and original assets."""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
def method(file, signature):
    text = (root / "src/FirstPerson" / file).read_text()
    start = text.index(signature)
    opening = text.index("{", start)
    depth, end = 1, opening + 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end] + "\n"

program = r'''
#include <iostream>
#include <stdexcept>
#include <vector>
using Uint32=unsigned;
Uint32 ticks=1000; Uint32 SDL_GetTicks(){return ticks;}
constexpr Uint32 HitMarkTime=280;
namespace Options { bool fpsHitSounds=true, fpsDamageNumbers=true; }
enum { FACTION_PLAYER, FACTION_HOSTILE };
struct BattleUnit {
 int faction=FACTION_HOSTILE,health=30,stun=0; bool visible=true;
 int getFaction()const{return faction;} bool getVisible()const{return visible;}
 int getHealth()const{return health;} int getStunlevel()const{return stun;}
};
struct Numbers { bool showing=true; bool update(Uint32){return showing;} std::vector<int> numbers()const{return showing?std::vector<int>{1}:std::vector<int>{};} };
struct View {
 bool visible=true; Uint32 hit=0,noHarm=0; bool kill=false; const Numbers *numbers=nullptr;
 bool shown()const{return visible;} Uint32 getHitMarkTick()const{return hit;}
 Uint32 getNoHarmTick()const{return noHarm;} bool getHitMarkKill()const{return kill;}
 void markNoHarm(){noHarm=ticks;} void setDamageNumbers(const Numbers *value){numbers=value;}
};
using FirstPersonView=View;
struct FirstPersonSounds {
 enum { HIT,KILL,NO_HARM }; std::vector<int> played;
 void play(int kind,int,float){played.push_back(kind);}
};
struct Map { int invalidations=0; void invalidate(){++invalidations;} };
struct FirstPersonMode;
struct BattlescapeState { FirstPersonMode *_firstPerson=nullptr; Map map; Map *_map=&map; };
struct FirstPersonMode {
 bool active=false; View *_view,*_isoView; FirstPersonSounds *_sounds; BattlescapeState *_state;
 Uint32 _hitMarkerHeard=0,_noHarmHeard=0,_isoHitMarkerHeard=0,_isoNoHarmHeard=0;
 Numbers _damageNumbers;
 bool isActive()const{return active;}
 void updateHitSounds(); void updateDamageNumbers(Uint32);
 static void unitStruck(BattlescapeState*,const BattleUnit*,int,int);
};
'''
for file, signature in [
    ("FirstPersonModeShooting.cpp", "void FirstPersonMode::updateHitSounds()"),
    ("FirstPersonModeShooting.cpp", "void FirstPersonMode::unitStruck("),
    ("FirstPersonModeHud.cpp", "void FirstPersonMode::updateDamageNumbers("),
]:
    program += method(file, signature)
program += r'''
void require(bool b,const char *s){if(!b)throw std::runtime_error(s);}
int main(){try {
 View fps,iso; FirstPersonSounds sound; BattlescapeState state;
 FirstPersonMode mode{false,&fps,&iso,&sound,&state}; state._firstPerson=&mode;
 for(bool active:{false,true}) {
  mode.active=active; auto &view=active?fps:iso;
  for(bool kill:{false,true}) {
   ++ticks;view.hit=ticks;view.kill=kill;size_t before=sound.played.size();
   mode.updateHitSounds();mode.updateHitSounds();
   require(sound.played.size()==before+1 && sound.played.back()==(kill?FirstPersonSounds::KILL:FirstPersonSounds::HIT),"Missing/duplicate hit or kill tick");
  }
  BattleUnit enemy; ++ticks;FirstPersonMode::unitStruck(&state,&enemy,30,0);
  size_t before=sound.played.size();mode.updateHitSounds();mode.updateHitSounds();
  require(sound.played.size()==before+1 && sound.played.back()==FirstPersonSounds::NO_HARM,"No-harm tick missing/replayed");
  enemy.visible=false;++ticks;FirstPersonMode::unitStruck(&state,&enemy,30,0);mode.updateHitSounds();
  require(sound.played.size()==before+1,"Unseen unit revealed by sound");
  enemy.visible=true;enemy.faction=FACTION_PLAYER;FirstPersonMode::unitStruck(&state,&enemy,30,0);mode.updateHitSounds();
  require(sound.played.size()==before+1,"Friendly unit got enemy confirmation");
  Options::fpsHitSounds=false;view.hit=++ticks;mode.updateHitSounds();
  Options::fpsHitSounds=true;mode.updateHitSounds();
  require(sound.played.size()==before+1,"Enabling audio replayed a muted hit");
  view.hit=++ticks;ticks+=HitMarkTime;mode.updateHitSounds();
  require(sound.played.size()==before+1,"Stale camera hit replayed");
  view.hit=view.noHarm=++ticks;mode.updateHitSounds();
  require(sound.played.size()==before+2 && sound.played.back()==FirstPersonSounds::KILL,"Hit did not take priority over no-harm");
 }
 mode.active=false;iso.visible=false;iso.hit=++ticks;size_t before=sound.played.size();mode.updateHitSounds();
 require(sound.played.size()==before,"Hidden camera played feedback");
 for(bool enabled:{false,true}) {
  Options::fpsDamageNumbers=enabled;mode.updateDamageNumbers(ticks);
  require((fps.numbers!=nullptr)==enabled && (iso.numbers!=nullptr)==enabled,"Damage option/view routing mismatch");
 }
 View resized;mode._isoView=&resized;mode.updateDamageNumbers(ticks);
 require(resized.numbers==&mode._damageNumbers,"Resized view lost live damage numbers");
 mode._isoView=nullptr;mode.updateDamageNumbers(ticks);
 std::cout<<"ISO_FEEDBACK_OK: hit/kill/no-harm, deduplication, disabled/stale/hidden audio, visibility, FPS/3DIso, damage option and resized view\n";
}catch(const std::exception &e){std::cerr<<e.what()<<"\n";return 1;}}
'''
with tempfile.TemporaryDirectory(prefix="iso-feedback-") as temp:
    folder=Path(temp); cpp=folder/"test.cpp"; binary=folder/"test"
    cpp.write_text(program)
    subprocess.run([*shlex.split(os.environ.get("CXX","c++")),"-std=c++17","-O2",str(cpp),"-o",str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
