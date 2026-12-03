#!/usr/bin/env python3
"""Exercise production 3DIso easing and gesture cancellation, with no game assets.

The native camera regression additionally checks picking after rotation and SDL
release recovery against the linked engine and a supplied test save.
"""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
source = (root / "src/FirstPerson/FirstPersonMode.cpp").read_text()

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
#include <iostream>
#include <stdexcept>
struct FirstPersonMode {
 struct IsoFreeDrag { int button=0; bool moved=false; double pan[2]={}; } _isoFreeDrag;
 double _isoFreeVelocity[4]={}, _isoFreeGlidePan[2]={};
 void cancelIsoCameraMotion();
};
void require(bool ok, const char *why) { if(!ok) throw std::runtime_error(why); }
'''
for signature in ("static double isoCameraFollow(", "static double isoCameraGlideSeconds(",
                  "void FirstPersonMode::cancelIsoCameraMotion("):
    program += method(signature)
program += r'''
int main() { try {
 int checks=0;
 for(double rate : {6.,9.,12.,14.,20.}) {
  for(int hz : {10,20,30,60,120,144,240}) {
   double value=0, elapsed=0;
   while(elapsed<0.25-1e-12) {
    const double dt=std::min(1./hz,0.25-elapsed);
    value+=(1-value)*isoCameraFollow(dt,rate);elapsed+=dt;
    require(value>=0&&value<=1,"camera easing overshoots");
   }
   require(std::abs(value-(1-std::exp(-0.25*rate)))<1e-12,"camera follow depends on frame rate");++checks;
  }
  require(isoCameraFollow(0,rate)==0,"zero-time frame moves camera");
 }
 for(int hz : {10,20,30,60,120,144,240}) {
  double velocity=120,position=0,elapsed=0;
  while(elapsed<0.5-1e-12) {
   const double dt=std::min(1./hz,0.5-elapsed);
   position+=velocity*isoCameraGlideSeconds(dt);
   velocity*=std::exp(-dt/0.25);elapsed+=dt;
  }
  require(std::abs(position-30*(1-std::exp(-2)))<1e-11,"camera glide distance depends on frame rate");++checks;
 }
 FirstPersonMode m;m._isoFreeDrag={2,true,{.6,-.4}};
 std::fill(m._isoFreeVelocity,m._isoFreeVelocity+4,120.);
 m._isoFreeGlidePan[0]=.8;m._isoFreeGlidePan[1]=-.2;
 m.cancelIsoCameraMotion();
 require(!m._isoFreeDrag.button&&!m._isoFreeDrag.moved,"cancel retains held gesture");
 for(double v:m._isoFreeVelocity)require(v==0,"cancel retains velocity");
 for(double v:m._isoFreeGlidePan)require(v==0,"cancel retains fractional scroll");
 m.cancelIsoCameraMotion();
 std::cout<<"ISO_CAMERA_MATH_OK: "<<checks<<" frame-rate comparisons (10–240 Hz); gesture cancellation\n";
 } catch(const std::exception &e) {std::cerr<<e.what()<<"\n";return 1;} }
'''
with tempfile.TemporaryDirectory(prefix="iso-camera-") as temp:
    cpp, binary = Path(temp)/"test.cpp", Path(temp)/"test"
    cpp.write_text(program)
    subprocess.run([*shlex.split(os.environ.get("CXX","c++")), "-std=c++17", "-O1",
                    "-fsanitize=undefined", "-fno-sanitize-recover=all", str(cpp), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
