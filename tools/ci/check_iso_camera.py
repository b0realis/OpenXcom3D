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
 struct IsoFreeDrag { int button=0; bool moved=false; double pan[2]={}; bool modifierDrag=false; } _isoFreeDrag;
 double _isoTurnNow=0, _isoTurnFrom=0, _isoTurnEased=0, _isoTurnTarget=0;
 double _isoTiltNow=0, _isoTiltFrom=0, _isoTiltEased=0, _isoTiltTarget=0;
 void drag(double turnStep, double tiltStep);
 double _isoFreeVelocity[4]={}, _isoFreeGlidePan[2]={};
 void cancelIsoCameraMotion();
};
void require(bool ok, const char *why) { if(!ok) throw std::runtime_error(why); }
'''
for signature in ("static double isoCameraFollow(", "static void followIsoOffset(", "static double isoCameraGlideSeconds(",
                  "void FirstPersonMode::cancelIsoCameraMotion("):
    program += method(signature)
program += """
struct Position { static constexpr int TileZ=24; };
struct FirstPersonView {
 double _isoShift[3]={};
 int isoMapWidth() const { return 640; }
 int isoMapHeight() const { return 400; }
 void isoPivot(double,double,int,double*) const;
"""
program += method("void setIsoShift(", (root / "src/FirstPerson/FirstPersonView.h").read_text()) + "};\n"
program += method("void FirstPersonView::isoPivot(", (root / "src/FirstPerson/FirstPersonView.cpp").read_text())
shared = (root / "src/FirstPerson/FirstPersonModeShared.h").read_text().splitlines()
program += "\n".join(line for line in shared if line.startswith(("const double ZoomFactor", "const double ZoomBoostFactor"))) + "\n"
scope = (root / "src/FirstPerson/FirstPersonModeCamera.cpp").read_text()
program += method("void FirstPersonMode::updateZoom(", scope)
program += method("double FirstPersonMode::fieldOfViewNow(", scope)
program += "void FirstPersonMode::drag(double turnStep, double tiltStep) { const bool turningDrag=true;\n"
program += method("if (turningDrag)") + "}\n"
gpu = (root / "src/FirstPerson/FirstPersonGpu.cpp").read_text()
program += "using Sint16 = short; const double ZScale = std::sqrt(2./3.);\n"
program += method("struct SurfacePlane", gpu) + ";\n"
program += r'''
int main() { try {
 // Independently project all eight corners, including tiles that cross
 // the eye or just graze a tilted view. Only wholly outside tiles may go.
 const float eye[]={475.5f,488.5f,38.5f};
 for (double yaw : {0.,0.73,2.1,3.8}) for (double tilt : {0.,0.5,1.2}) {
  const double depth[]={cos(yaw)*cos(tilt),sin(yaw)*cos(tilt),-sin(tilt)};
  const double right[]={-sin(yaw),cos(yaw),0};
  const double up[]={cos(yaw)*sin(tilt),sin(yaw)*sin(tilt),cos(tilt)};
  for (auto axis : {right,up}) for (double sign : {-1.,1.}) for (double span : {0.,220.}) {
   SurfacePlane plane;
   plane.set(eye,depth,axis,sign,0.65,span);
   for (Sint16 x=0;x<100;x+=3) for (Sint16 y=0;y<100;y+=5) for (Sint16 z=0;z<8;++z) {
    const Sint16 tile[]={x,y,z};
    double best=-1e9;
    for (int i=0;i<8;++i) {
     const double delta[]={(x+(i&1))*16-eye[0],(y+((i>>1)&1))*16-eye[1],((z+(i>>2))*24-eye[2])*ZScale};
     auto dot=[&](const double *a){return a[0]*delta[0]+a[1]*delta[1]+a[2]*delta[2];};
     best=std::max(best,sign*dot(axis)+0.65*(span?span:dot(depth)));
    }
    if(best>=0)require(!plane.outside(tile),"Visible tile clipped at camera edge");
    if(best<-1)require(plane.outside(tile),"Distant tile submitted outside view");
   }
  }
 }
 for(int hz : {10,15,30,60,144,240}) for(int fov : {50,75,110}) {
  FirstPersonMode scope; Options::fpsFieldOfView=fov;
  const double unzoomed=std::tan(scope.fieldOfViewNow()*Pi/360.0);
  keys[0]=true; keys[1]=false;
  auto advance=[&](double target,double seconds) {
   const double start=scope._zoom;
   for(double elapsed=0;elapsed<seconds-1e-12;) {
    const double dt=std::min(1./hz,seconds-elapsed); elapsed+=dt;
    scope.updateZoom(dt);
    const double expected=start*std::pow(target/start,elapsed/seconds);
    require(std::abs(scope._zoom-expected)<1e-10,"Scope doubling time changed");
    require(std::abs(unzoomed/std::tan(scope.fieldOfViewNow()*Pi/360.0)-expected)<1e-10,"Scope magnification differs from counter");
   }
  };
  advance(4.,0.7); keys[1]=true; advance(8.,0.35);
  keys[1]=false; advance(4.,0.35); keys[0]=false; advance(1.,0.7);
  keys[0]=keys[1]=true; advance(8.,1.05); scope.updateZoom(2.);
  require(scope._zoom==8.,"Boost overshoot");
  keys[0]=false; advance(2.,0.7);
  keys[0]=true; advance(4.,0.35); // reverse while still boosted
  keys[0]=keys[1]=false; scope.updateZoom(2.);
  require(scope._zoom==1.,"Zoom release overshoot");
 }
 FirstPersonMode cam;
 cam._isoTurnNow=25; cam._isoTurnTarget=cam._isoTurnEased=90;
 cam._isoTiltNow=10; cam._isoTiltTarget=cam._isoTiltEased=30;
 cam._isoFreeDrag.modifierDrag=true;
 cam.drag(-3.,2.);
 require(cam._isoTurnNow==22 && cam._isoTiltNow==12,"Ctrl drag lagged or jumped to button target");
 cam.drag(-1.,80.);
 require(cam._isoTurnNow==21 && cam._isoTurnTarget==21 && cam._isoTurnFrom==21 && cam._isoTurnEased==21,"Ctrl drag restarts turn animation");
 require(cam._isoTiltNow==50 && cam._isoTiltTarget==50 && cam._isoTiltFrom==50 && cam._isoTiltEased==50,"Ctrl drag tilt snaps back");
 cam.cancelIsoCameraMotion(); cam.drag(1.,-5.);
 require(cam._isoTurnNow==21 && cam._isoTurnTarget==22 && cam._isoTiltNow==50 && cam._isoTiltTarget==45,"FREE drag lost smoothing");
 int checks=0;
 // On a rotated map, even a small horizontal pivot error shows up as a sideways kick.
 for(int hz : {10,30,60,144,240}) {
  FirstPersonView view;
  double shown[3]={}, pivot[3], origin[3];
  view.isoPivot(-120,-37,0,origin);
  for(int level : {0,1,2,1,0,3,2}) {
   const double goal[]={-120.,-37.+level*24.,level*24.};
   for(int frame=0;frame<3;++frame) {
    followIsoOffset(shown,goal,1./hz,level==0);
    view.setIsoShift(goal[0]-shown[0],goal[1]-shown[1],shown[2]-goal[2]);
    view.isoPivot(goal[0],goal[1],level,pivot);
    require(std::abs(pivot[0]-origin[0])<1e-8 && std::abs(pivot[1]-origin[1])<1e-8,"floor step moved pivot sideways");
    require(std::abs(pivot[2]-shown[2])<1e-8 && (level || pivot[2]==0),"floor cut and displayed height diverged");
   }
  }
 }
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
