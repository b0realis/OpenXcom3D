#!/usr/bin/env python3
"""Exercise production 3DIso blit routing with counted rendering services.

No game assets are needed. The GPU stand-in records submissions and completed
pictures; check_iso_display.py separately tests real GPU/display composition.
"""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
source = (root / "src/FirstPerson/FirstPersonMode.cpp").read_text()
start = source.index("\tconst bool isoShown =", source.index("bool FirstPersonMode::blit()"))
end = source.index("\n\tif (shellDrawsEyes)", start)
blit = source[start:end]
view = (root / "src/FirstPerson/FirstPersonView.h").read_text()
start = view.index("bool cardOnCard(")
card_on_card = view[start:view.index("\n\t}", start) + 3]

def inline_method(name, result="void"):
    line = next(line.strip() for line in view.splitlines() if line.strip().startswith(result + " " + name + "("))
    assert "{" in line and line.endswith("}"), name
    return line

program = r'''
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <unordered_set>
#include <vector>
// This fixture has no desktop controller. The native controller suite
// exercises the wheel as part of the same blit on desktop SDL.
#define SDL_VERSION_ATLEAST(major, minor, patch) 1
struct SDL_Surface {};
using Uint32 = unsigned;
Uint32 SDL_GetTicks(){ static Uint32 now=0; return now+=16; }
void SDL_FillRect(SDL_Surface*, void*, int) {}
namespace Options { const int baseYResolution = 180; }
struct Surface {
    Surface(int w=320,int h=180):width(w),height(h){}
    SDL_Surface surface;
    SDL_Surface *getSurface(){return &surface;}
    void clear(){picture=0;}
    int width=320, height=180, y=0, draws=0, blits=0, picture=0;
    bool _redraw=true, visible=true;
    virtual ~Surface() = default;
    int getWidth() const { return width; } int getHeight() const { return height; }
    int getY() const { return y; } void setY(int value) { y=value; }
    bool getVisible() const { return visible; }
    virtual void draw() { _redraw=false; ++draws; ++picture; }
    void blit(SDL_Surface*) { if(visible) { if(_redraw) draw(); ++blits; } }
    Surface *getHiddenVeil() const { return nullptr; } // (the map's: no hidden movement screen dissolving here)
};
unsigned firstPersonGpuGeneration();
struct FirstPersonView : Surface {
    bool onCard=false;
    bool _cardOnCard=false;
    bool _hasTrueColor=false, _hasCardPicture=false;
    unsigned _cardTexture=0, _cardGeneration=0;
    void *_cardFence=nullptr;
    bool isoOnCard() const { return onCard; }
''' + inline_method("directFrame", "bool") + "\n" + card_on_card + "\n" + inline_method("discardPicture") + r'''
    bool gpu=true, full=true, _cardStarted=false;
    int starts=0;
    bool shown() const { return visible; }
    bool cardFramePending() const { return _cardStarted; }
    bool startCardFrame() {
        // A whole-frame GPU view uses the turned camera, outside the readback pipeline.
        if(onCard || !gpu || !visible || !_redraw) return false;
        ++starts; _cardStarted=true; return true;
    }
    void draw() override { Surface::draw(); _cardStarted=false; }
    const int *isoFullColours() const { return full ? &picture : nullptr; }
''' + inline_method("drawIfAsked") + "\n" + inline_method("finishCardFrame") + "\n" + inline_method("blitPicture") + r'''
};
struct Screen {
    int width=1920, height=1080;
    void getPictureArea(int &x,int &y,int &w,int &h) { x=y=0; w=width; h=height; }
};
struct State {
    const int *getPalette()const{return nullptr;}
    Surface map, hud, warning, debug;
    Surface *_map=&map, *_warning=&warning, *_txtDebug=&debug;
    bool _isMouseScrolling=false;
    std::vector<Surface*> _surfaces;
};
struct Game {
    Screen screen; State *top=nullptr;
    bool isState(State *state) const { return state==top; }
    Screen *getScreen() { return &screen; }
};
unsigned generation=1;
unsigned firstPersonGpuGeneration(){return generation;}
namespace FirstPerson {
    unsigned presentedTexture=0;
    void presentOnCard(unsigned id,void*,SDL_Surface*,int,const int*) { presentedTexture=id; }
    const Surface *presented=nullptr; int lastPicture=-1;
    int presentKey(SDL_Surface*) { return 0; }
    void presentView(const Surface *view,const int*) { presented=view; lastPicture=view->picture; }
}
struct Mode {
    Game *_game; State *_state; FirstPersonView *_isoView;
    Uint32 _isoBlitTick=0;
    double _isoBlitMs=0;
    struct { bool iso=false; double cards=0,submit=0; } frameLog;
    FirstPersonView *_mapCamera=nullptr, *_soldierCam=nullptr, *_preview=nullptr;
    bool _isoPipelined=false; int _isoPipeSize[2]={}; double _isoHudSlide=0;
    struct { bool modifierDrag=false, moved=false; } _isoFreeDrag;
    std::unordered_set<Surface*> _ownSurfaces;
    void drawOverlays(SDL_Surface*,bool,bool) {}
    void drawMovementReach(SDL_Surface*) {} // No movement key held in the popup regression.
    void drawIsoMapOverlay(bool) { _state->_map->draw(); } // (the map drawn for 3DIso's overlay pass)
    void blit() {
        SDL_Surface output; SDL_Surface *screen=&output;
        const bool full3D=false, composing=false;
''' + blit + r'''
    }
};
void require(bool condition,const char *message) { if(!condition) throw std::runtime_error(message); }
void check(bool display,bool sameSize,bool gpu,bool pendingAtPopup) {
    Game game; State battle, popup, nested; FirstPersonView iso;
    if(sameSize) { game.screen.width=320; game.screen.height=180; }
    iso.width=display?game.screen.width:320; iso.height=display?game.screen.height:180;
    iso.gpu=gpu; iso.full=display;
    Mode mode{&game,&battle,&iso}; mode._ownSurfaces.insert(&iso);
    battle._surfaces={&battle.map,&iso,&battle.hud};
    game.top=&battle;
    for(int frame=0;frame<(pendingAtPopup?3:1);++frame) { iso._redraw=true; mode.blit(); }
    const bool pipeline=gpu && !getenv("OXC3D_ISO3D_NOAHEAD") && !getenv("OXC3D_ISO3D_NOPIPE");
    require(iso.cardFramePending()==(pipeline&&pendingAtPopup),"Unexpected warm-up pipeline state");
    game.top=&popup;
    int submitted=iso.starts, drawn=iso.draws;
    mode.blit();
    require(iso.starts==submitted,"Popup submitted another 3DIso world frame");
    require(!iso.cardFramePending() && !mode._isoPipelined,"Popup retained an in-flight world frame");
    require(iso.draws-drawn<=2,"Popup did not settle the pending picture");
    const int frozen=iso.picture;
    drawn=iso.draws;
    int hudBlits=battle.hud.blits;
    for(int frame=0;frame<60;++frame) {
        game.top=frame%2?&nested:&popup;
        FirstPerson::presented=nullptr;
        mode.blit();
        require(iso.starts==submitted && iso.draws==drawn,"Paused world was rendered again");
        if(display) require(FirstPerson::presented==&iso && FirstPerson::lastPicture==frozen,
                            "Cached display picture was lost beneath the popup");
    }
    require(battle.hud.blits==hudBlits+60,"Popup hid the battlescape HUD");
    // A legitimate invalidation while paused must refresh once, then remain cached.
    if(display) { iso.width=game.screen.width=1280; iso.height=game.screen.height=720; }
    iso._redraw=true; mode.blit();
    require(iso.starts==submitted && iso.draws==drawn+1,"Paused invalidation was lost or submitted asynchronously");
    mode.blit(); require(iso.draws==drawn+1,"Paused invalidation kept redrawing");
    game.top=&battle; iso._redraw=true; mode.blit();
    require(iso.picture>frozen && !iso.cardFramePending(),"Resume did not present a fresh first frame");
    iso._redraw=true; mode.blit();
    require(iso.cardFramePending()==pipeline,"Resume did not restore the normal pipeline");
    mode._isoFreeDrag={true,true};
    iso._redraw=true; mode.blit();
    require(!iso.cardFramePending() && !mode._isoPipelined,"Ctrl-drag presented a stale world frame");
    mode._isoFreeDrag={};
    iso._redraw=true; mode.blit();
    require(!iso.cardFramePending(),"Ctrl release repeated the dragged picture");
    iso._redraw=true; mode.blit();
    require(iso.cardFramePending()==pipeline,"Pipeline did not recover after Ctrl-drag");
}
void checkCardPopup() {
    Game game; State battle,popup; FirstPersonView iso;
    Mode mode{&game,&battle,&iso};
    battle._surfaces={&battle.map,&iso,&battle.hud};
    mode._ownSurfaces.insert(&iso);
    iso.onCard=iso._cardOnCard=true; iso._cardTexture=37; iso._cardGeneration=generation;
    game.top=&battle; mode.blit();
    require(FirstPerson::presentedTexture==37,"GPU texture was never presented");
    game.top=&popup; FirstPerson::presentedTexture=0; mode.blit();
    require(FirstPerson::presentedTexture==37,"Popup lost the last GPU texture");
    ++generation; FirstPerson::presentedTexture=0; mode.blit();
    require(!FirstPerson::presentedTexture,"Reopened GPU reused a previous context's texture");
}
void checkFrozenCamera() {
    // The Deck presents a texture directly. A popup, or a frozen camera,
    // still flips the window while the view is not drawing new frames.
    FirstPersonView camera;
    camera._cardOnCard=true; camera._cardGeneration=generation;
    camera._cardTexture=19; camera._cardFence=&camera;
    for (int i=0;i<60;++i) {
        unsigned texture=0;
        void *fence=&camera;
        require(camera.cardOnCard(texture,fence) && texture==19,"Paused camera lost its GPU texture");
        require(fence==(i==0?&camera:nullptr),"A GPU fence was lost or consumed twice");
    }
    ++generation;
    unsigned texture=0; void *fence=nullptr;
    require(!camera.directFrame() && !camera.cardOnCard(texture,fence),"Camera reused a texture after GPU reset");
    camera._cardOnCard=camera._hasTrueColor=camera._hasCardPicture=true;
    camera._cardGeneration=generation;
    camera.discardPicture();
    require(!camera.cardOnCard(texture,fence) && !camera._hasTrueColor && !camera._hasCardPicture,
            "The black feed retained an earlier picture");
}
int main() { try {
    checkFrozenCamera();
    checkCardPopup();
    for(bool display:{true,false}) for(bool sameSize:{false,true})
        for(bool gpu:{true,false}) for(bool pending:{true,false}) check(display,sameSize,gpu,pending);
    std::cout<<"ISO_POPUP_OK: 16 readback cases, GPU reset, popup entry, nested dialogs, resize, resume, frozen FPS and black feed\n";
} catch(const std::exception &error) { std::cerr<<error.what()<<"\n"; return 1; } }
'''
with tempfile.TemporaryDirectory(prefix="iso-popup-") as folder:
    folder = Path(folder)
    cpp, binary = folder / "test.cpp", folder / "test"
    cpp.write_text(program)
    subprocess.run([*shlex.split(os.environ.get("CXX", "c++")), "-std=c++17", "-O2", str(cpp), "-o", str(binary)], check=True)
    for setting in (None, "OXC3D_ISO3D_NOPIPE", "OXC3D_ISO3D_NOAHEAD"):
        env = {key: value for key, value in os.environ.items() if key not in ("OXC3D_ISO3D_NOPIPE", "OXC3D_ISO3D_NOAHEAD")}
        if setting:
            env[setting] = "1"
        print("Mode:", setting or "normal pipeline", flush=True)
        subprocess.run([str(binary)], env=env, check=True)
