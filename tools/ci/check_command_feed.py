#!/usr/bin/env python3
"""Exercise command-feed windows, lettering, filtering bounds and camera timing without game data."""
from pathlib import Path
import os
import re
import shlex
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[2]
source = Path(os.environ.get('FEED_SOURCE', str(root / 'src/FirstPerson/FirstPersonModeFeed.cpp'))).read_text()

def method(signature, source=source):
    start = source.index(signature)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end] + '\n'

program = r'''
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>
using Uint8=uint8_t;using Uint32=uint32_t;
struct SDL_Rect {int x,y,w,h;};
struct SDL_Surface {int w,h,pitch;void *pixels;};
struct Surface {SDL_Surface surface;SDL_Surface *getSurface(){return &surface;}};
Uint32 ticks=0;Uint32 SDL_GetTicks(){return ticks;}
struct CommandFeed {
 enum Vision {VISION_PLAIN,VISION_NIGHT,VISION_NIGHT_PLUS,VISION_THERMAL};
 Vision vision=VISION_PLAIN;int swayX=0,swayY=0;
 Uint8 grey[3][256]={},green[3][256]={},cool[3][256]={},hot[3][256]={},snow[8]={};
 std::unique_ptr<Surface> mask;Uint32 noise=0x9E3779B9u;
 Uint32 random(){noise^=noise<<13;noise^=noise>>17;noise^=noise<<5;return noise;}
};
struct FirstPersonMode {CommandFeed *_feed;void filterDrone(SDL_Surface*,const SDL_Rect&);};
void require(bool ok,const char *why){if(!ok)throw std::runtime_error(why);}
'''
program += re.search(r'const int FeedSnowEvery = .*?;', source).group() + '\n'
program += re.search(r'const double FeedFollowRate = .*?;', source).group() + '\n'
# Record invalid copy lengths before libc can corrupt memory. This exercises the
# production clipping arithmetic safely on platforms without AddressSanitizer.
program += r'''
void checkedMove(void *dst,const void *src,size_t bytes) {
 if(bytes>40*16)throw std::runtime_error("drone tear requested an invalid copy length");
 std::memmove(dst,src,bytes);
}
'''
program += method('void FirstPersonMode::filterDrone(').replace('std::memmove(', 'checkedMove(')
if len(sys.argv) == 1:
    shared = (root / 'src/FirstPerson/FirstPersonModeShared.h').read_text()
    program += 'struct SDL_Color {Uint8 r,g,b;};\n'
    program += method('inline Uint8 nearestColor(', shared)
    program += method('struct LetterInk') + ';\n'
    program += r'''
void lettering(){
 // TFTD: INVENTORY used base 4 and its darkest outline used 4 + 5, bright red.
 SDL_Color palette[256]={};
 palette[4]={135,135,179};palette[5]={83,111,147};palette[6]={75,107,147};
 palette[7]={23,23,99};palette[9]={255,27,27};palette[119]={0,15,55};
 LetterInk ink;
 ink.set(palette,4,119);
 require(ink[0]==0 && ink[1]==4,"lost transparency or letter face");
 for(int shade=1;shade<=5;++shade)
     require(ink[shade]!=0 && palette[ink[shade]].b>=palette[ink[shade]].r,"red in a grey label");
 require(ink[5]!=ink[1] && ink[255]==ink[5],"font shadow or extended glyph shade");
 ink.set(palette,9,119);
 require(ink[1]==9,"intentional red warning lost");
 palette[255]={187,125,204};
 ink.set(palette,255,119);
 require(ink[1]==255 && ink[5]!=0,"end of palette wrapped to transparency");
 std::cout<<"FEED_LETTERING_OK: TFTD labels, warning colours and extended font shades\n";
}
'''
    program += method('static double feedFollowPosition(')
    # Window geometry and camera transitions without a renderer or original assets.
    for name in ('FeedArrowLong', 'FeedBorder'):
        program += re.search(r'const int ' + name + r' = .*?;', source).group() + '\n'
    program += method('SDL_Rect makeRect(')
    program += 'struct Drone {\n'
    for signature in ('enum Maximised', 'enum ButtonKind', 'struct Button'):
        program += method(signature) + ';\n'
    program += r'''
 Maximised maximised=MAX_NONE; bool iso=true;
 SDL_Rect dronePicture{},bigPicture{},handStrip{};
 int top=0,ui=1;
 std::vector<Button> buttons;
'''
    program += source[source.index('int miniScale ='):source.index('void snap()')]
    program += method('void snap()') + method('void maximise(Maximised') + method('double zoom() const')
    program += method('const SDL_Rect &dronePictureNow()') + method('void addDroneArrows(')
    program += r'''
};
void timing(){
 Drone d;
 for(int scale : {1,2})for(double angle : {-357.,-150.,-41.,16.,57.,122.,285.}){
  d.miniScale=scale; d.maximise(Drone::MAX_DRONE); d.freeCamera=true;
  d.turn=angle;d.tilt=17;d.freeZoom=1.5;d.drag.button=3;
  require(d.zoom()==1.5,"FREE zoom not applied");
  d.maximise(Drone::MAX_NONE);
  require(!d.freeCamera && !d.drag.button && !d.tilt,"Small drone retained FREE controls");
  require(std::abs(std::remainder(d.turn-angle,360.))<=45 && std::fmod(d.turn,90.)==0,"Wrong quarter turn");
  require(d.zoom()==(scale==1?.75:.5),"Lost compact drone zoom");
 }
 d.iso=false;require(d.zoom()==1.,"Zoom leaked into the classic drone");
 d.handStrip={4,180,120,10};d.top=14;d.maximise(Drone::MAX_TABS);
 require(d.top<0 && !d.handStrip.w && !d.iso,"stale HUD or inventory layout when expanding tabs");
 d.maximise(Drone::MAX_NONE);
 for(int scale : {1,2,3})for(int height : {85,135,185})for(int panel : {0,56}){
  d.ui=scale;d.dronePicture={scale,114*scale,318*scale,height*scale};
  d.buttons.clear();d.addDroneArrows(panel*scale);
  require(d.buttons.size()>=4,"lost pan controls");
  for(size_t i=0;i<d.buttons.size();++i){
   auto a=d.buttons[i].box;
   require(a.y>=114*scale && a.y+a.h<=(114+height-panel)*scale,"arrow overlaps toolbar or title");
   for(size_t j=0;j<i;++j){
    auto b=d.buttons[j].box;
    require(a.x+a.w<=b.x || b.x+b.w<=a.x || a.y+a.h<=b.y || b.y+b.h<=a.y,"overlapping drone controls");
   }
  }
 }
 std::cout<<"FEED_WINDOWS_OK: tab transitions and 18 drone layouts with and without the toolbar\n";
 int cases=0;
 for(int hz:{10,20,30,60,120,144,240})for(double target:{-100.,-.5,.5,100.}){
  double at=0,t=0;
  while(t<.5-1e-12){double dt=std::min(1./hz,.5-t);at=feedFollowPosition(at,target,dt);t+=dt;}
  require(std::abs(at-target*(1-std::exp(-.5*FeedFollowRate)))<1e-11,"FOLLOW depends on frame rate");++cases;
 }
 require(feedFollowPosition(0,100,0)==0,"FOLLOW moves without elapsed time");
 std::cout<<"FEED_FOLLOW_OK: "<<cases<<" comparisons, 10–240 Hz and zero-time frame\n";
}
'''
else:
    program += 'void lettering() {} void timing() {}\n'
program += r'''
int main(){try{
 lettering();timing();CommandFeed feed;FirstPersonMode mode{&feed};int cases=0;
 for(auto table:{feed.grey,feed.green,feed.cool,feed.hot})for(int shade=0;shade<3;++shade)for(int c=0;c<256;++c)table[shade][c]=Uint8(c/2+shade);
 for(int vision=0;vision<4;++vision)for(int w:{1,2,3,7,8,32})for(int h:{1,3,16})for(int x:{-9,0,1,29,40})for(int y:{-4,0,1,15,20}){
  std::vector<Uint8> pixels(40*16,201),mask(32*16,201);
  SDL_Surface screen{32,16,40,pixels.data()};SDL_Rect picture{x,y,w,h};
  feed.vision=CommandFeed::Vision(vision);feed.mask.reset(new Surface{{32,16,32,mask.data()}});feed.swayX=3;feed.swayY=-2;
  ticks=cases%2?3701:2000;mode.filterDrone(&screen,picture);
  for(int row=0;row<16;++row)for(int col=0;col<40;++col){
   bool inside=col<32&&col>=x&&col<x+w&&row>=y&&row<y+h;
   if(!inside)require(pixels[row*40+col]==201,"filter writes outside clipped picture or pitch");
  }++cases;
 }
 std::cout<<"FEED_FILTER_OK: "<<cases<<" clipped rectangles, tiny widths, palettes, masks and row padding\n";
}catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}}
'''
with tempfile.TemporaryDirectory(prefix='command-feed-') as temp:
    cpp, binary = Path(temp)/'test.cpp', Path(temp)/'test'
    cpp.write_text(program)
    subprocess.run([*shlex.split(os.environ.get('CXX', 'c++')), '-std=c++17', '-O1',
                    '-fsanitize=undefined', '-fno-sanitize-recover=all',
                    str(cpp), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True, timeout=30)
