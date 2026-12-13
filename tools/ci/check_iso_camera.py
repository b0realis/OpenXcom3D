#!/usr/bin/env python3
"""Exercise 3DIso camera motion and first-person scope magnification without game assets.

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

def method(signature, source=source):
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
namespace Options { int keyFpsZoom=0, keyFpsJump=1, fpsFieldOfView=75; }
namespace FirstPerson { constexpr int PadLT=0; bool controllerButton(int) { return false; } }
bool keys[2]={};
bool isKeyHeld(int key) { return keys[key]; }
bool gameModifierHeld() { return false; }
constexpr double Pi=3.14159265358979323846;
struct FirstPersonMode {
 bool _zoomButtonHeld=false, _mouseLook=true;
 double _zoom=1.0;
 bool wantsMouseCapture() const { return true; }
 bool isActive() const { return true; }
 bool vrOn() const { return false; }
 void updateZoom(double elapsedSeconds);
 double fieldOfViewNow() const;
 struct IsoFreeDrag { int button=0; bool moved=false; double pan[2]={}; } _isoFreeDrag;
 double _isoFreeVelocity[4]={}, _isoFreeGlidePan[2]={};
 void cancelIsoCameraMotion();
};
void require(bool ok, const char *why) { if(!ok) throw std::runtime_error(why); }
'''
for signature in ("static double isoCameraFollow(", "static double isoCameraGlideSeconds(",
                  "void FirstPersonMode::cancelIsoCameraMotion("):
    program += method(signature)
shared = (root / "src/FirstPerson/FirstPersonModeShared.h").read_text().splitlines()
program += "\n".join(line for line in shared if line.startswith(("const double ZoomFactor", "const double ZoomBoostFactor"))) + "\n"
scope = (root / "src/FirstPerson/FirstPersonModeCamera.cpp").read_text()
program += method("void FirstPersonMode::updateZoom(", scope)
program += method("double FirstPersonMode::fieldOfViewNow(", scope)
program += r'''
int main() { try {
 for(int hz : {30,60,144}) for(int fov : {50,75,110}) {
  FirstPersonMode scope; Options::fpsFieldOfView=fov;
  const double unzoomed=std::tan(scope.fieldOfViewNow()*Pi/360.0);
  keys[0]=true; keys[1]=false;
  auto advance=[&](double target,double seconds) {
   const double start=scope._zoom;
   for(double elapsed=0;elapsed<seconds-1e-12;) {
    const double dt=std::min(1./hz,seconds-elapsed); elapsed+=dt;
    scope.updateZoom(dt);
    const double expected=start+(target-start)*elapsed/seconds;
    require(std::abs(scope._zoom-expected)<1e-10,"Uneven scope counter");
    require(std::abs(unzoomed/std::tan(scope.fieldOfViewNow()*Pi/360.0)-expected)<1e-10,"Scope magnification differs from counter");
   }
  };
  advance(4.,0.7); keys[1]=true; advance(8.,4.*0.7/3.);
  keys[1]=false; advance(4.,4.*0.7/3.); keys[0]=false; advance(1.,0.7);
 }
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
 std::cout<<"ISO_CAMERA_MATH_OK: "<<checks<<" frame-rate comparisons (10–240 Hz); gesture cancellation; scope timing and optical magnification in both directions\n";
 } catch(const std::exception &e) {std::cerr<<e.what()<<"\n";return 1;} }
'''
with tempfile.TemporaryDirectory(prefix="iso-camera-") as temp:
    cpp, binary = Path(temp)/"test.cpp", Path(temp)/"test"
    cpp.write_text(program)
    subprocess.run([*shlex.split(os.environ.get("CXX","c++")), "-std=c++17", "-O1",
                    "-fsanitize=undefined", "-fno-sanitize-recover=all", str(cpp), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
