#include "FirstPerson/FirstPersonApi.h"
#include "FirstPerson/FirstPersonController.h"
#include "FirstPerson/ControllerKeyboardState.h"
#include "FirstPerson/FirstPersonMode.h"
#include "Battlescape/BattlescapeState.h"
#include "Savegame/SavedGame.h"
#include "Savegame/SavedBattleGame.h"
#include "Savegame/BattleUnit.h"
#include "Engine/Game.h"
#include "Engine/Options.h"
#include "Engine/CrossPlatform.h"
#include "Engine/State.h"
#include "Engine/Exception.h"
#include "Engine/Screen.h"
#include "Engine/Action.h"
#include "Interface/TextEdit.h"
#include "Interface/TextButton.h"
#include <SDL_loadso.h>
#include <cmath>
#include <iostream>
#include <stdexcept>
#undef main
using namespace OpenXcom;
using namespace OpenXcom::FirstPerson;
namespace OpenXcom { Exception::Exception(const std::string &s):std::runtime_error(s){} }
template<class Tag,auto Value>struct Access {friend auto member(Tag){return Value;}};
struct Init {friend auto member(Init);};template struct Access<Init,&Game::_init>;
struct States {friend auto member(States);};template struct Access<States,&Game::_states>;
struct Selected {friend auto member(Selected);};template struct Access<Selected,&ControllerKeyboardState::_selected>;
struct Edit {friend auto member(Edit);};template struct Access<Edit,&ControllerKeyboardState::_edit>;
struct Mode {friend auto member(Mode);};template struct Access<Mode,&BattlescapeState::_firstPerson>;
struct Turn {friend auto member(Turn);};template struct Access<Turn,&FirstPersonMode::_isoTurnTarget>;
struct TestState : State {
 TextEdit *field; int clicks=0, changes=0, entered=0, returned=0; bool capture=false;
 TestState() {
  setStandardPalette("PAL_GEOSCAPE"); field=new TextEdit(this,150,18,20,20);add(field);field->setColor(208);field->setText("Aquanaut");field->onChange((ActionHandler)&TestState::changed);field->onEnter((ActionHandler)&TestState::enter);field->onKeyboardPress((ActionHandler)&TestState::returnedKey);
 }
 void changed(Action*) { ++changes; }
 void enter(Action*) { ++entered; }
 void returnedKey(Action *a) { if(a->getDetails()->key.keysym.sym==SDLK_RETURN)++returned; }
 bool wantsMouseCapture() const override { return capture; }
 void handle(Action *a) override { if(a->getDetails()->type==SDL_MOUSEBUTTONDOWN)++clicks; State::handle(a); }
};
void require(bool ok,const char *what){if(!ok)throw std::runtime_error(what);std::cout<<"PASS "<<what<<std::endl;}
int main(int argc,char **argv){try{
 SDL_putenv(const_cast<char*>("SDL_VIDEODRIVER=dummy"));SDL_putenv(const_cast<char*>("SDL_AUDIODRIVER=dummy"));
 CrossPlatform::processArgs(argc,argv);if(!Options::init())return 1;
 Options::displayWidth=1280;Options::displayHeight=800;Options::baseXResolution=640;Options::baseYResolution=400;
 Options::useOpenGL=Options::fullscreen=false;Options::fpsTrueColor=false;Options::mute=true;Options::oxceRawScreenShots=false;
 Game game("Controller validation");State::setGamePtr(&game);Options::updateMods();game.loadMods();game.loadLanguages();
 auto *state=new TestState;game.setState(state);state->init();game.*member(Init{})=true;
 auto top=[&](){return (game.*member(States{})).back();};
 auto initTop=[&](){top()->init();game.*member(Init{})=true;};
 auto tick=[&](){SDL_PumpEvents();controllerFrame(&game,top());SDL_Delay(8);};
 std::cout<<"FOCUS "<<(int)SDL_GetAppState()<<std::endl;
 require((SDL_GetAppState()&SDL_APPINPUTFOCUS)!=0,"dummy engine has input focus");
 void *lib=SDL_LoadObject("@rpath/libSDL2-2.0.0.dylib");require(lib,"SDL2 bridge library");
 auto init=(int(*)(Uint32))SDL_LoadFunction(lib,"SDL_InitSubSystem");init(0x2000);
 auto attach=(int(*)(int,int,int,int))SDL_LoadFunction(lib,"SDL_JoystickAttachVirtual");
 auto detach=(int(*)(int))SDL_LoadFunction(lib,"SDL_JoystickDetachVirtual");
 auto open=(void*(*)(int))SDL_LoadFunction(lib,"SDL_JoystickOpen");
 auto close=(void(*)(void*))SDL_LoadFunction(lib,"SDL_JoystickClose");
 auto axis=(int(*)(void*,int,Sint16))SDL_LoadFunction(lib,"SDL_JoystickSetVirtualAxis");
 auto button=(int(*)(void*,int,Uint8))SDL_LoadFunction(lib,"SDL_JoystickSetVirtualButton");
 auto mapped=(int(*)(int))SDL_LoadFunction(lib,"SDL_IsGameController");
 int device=attach(1,6,15,0);require(device>=0&&mapped(device),"virtual mapped Xbox-position gamepad");void *joy=open(device);
 axis(joy,4,-32768);axis(joy,5,-32768);tick();tick();
 button(joy,PadA,1);tick();require(state->clicks==1,"A sends one click");tick();require(state->clicks==1,"held A does not repeat clicks");button(joy,PadA,0);tick();
 state->capture=true;axis(joy,0,24000);tick();require(controllerAxis(0)==0,"mode transition suppresses held stick");axis(joy,0,0);tick();axis(joy,0,24000);tick();require(controllerAxis(0)>.5,"left stick supplies analog movement");
 SDL_Event lost={};lost.type=SDL_ACTIVEEVENT;lost.active.state=SDL_APPINPUTFOCUS;lost.active.gain=0;controllerPhysicalEvent(lost);require(controllerAxis(0)==0,"focus-loss event clears input even while game is paused");tick();require(controllerAxis(0)==0,"returning focus waits for a neutral pad");axis(joy,0,0);tick();axis(joy,0,24000);tick();
 Options::fpsController=false;tick();require(controllerAxis(0)==0,"disabling gamepads clears movement");Options::fpsController=true;tick();require(controllerAxis(0)==0,"reenabling waits for neutral");axis(joy,0,0);tick();
 state->capture=false;tick();tick();state->field->setFocus(true);state->field->setHidden(true);require(!state->getFocusedTextEdit(),"hidden text field cannot open keyboard");state->field->setHidden(false);button(joy,PadA,1);tick();
 auto keyboard=dynamic_cast<ControllerKeyboardState*>(top());require(keyboard,"focused text opens controller keyboard");initTop();button(joy,PadA,0);tick();tick();
 game.getScreen()->clear();keyboard->blit();game.getScreen()->flip();game.getScreen()->screenshot("keyboard.png");
 auto pressPad=[&](int b){button(joy,b,1);tick();button(joy,b,0);tick();};
 pressPad(PadDown);require(keyboard->*member(Selected{})==10,"D-pad selects next keyboard row");pressPad(PadY);pressPad(PadA);require((keyboard->*member(Edit{}))->getText()=="AquanautQ","Shift types an uppercase letter");pressPad(PadX);require((keyboard->*member(Edit{}))->getText()=="Aquanaut","erase removes draft character");pressPad(PadY);pressPad(PadUp);
 button(joy,PadA,1);tick();button(joy,PadA,0);tick();require((keyboard->*member(Edit{}))->getText()=="Aquanaut1","keyboard inserts selected character");
 button(joy,PadStart,1);tick();require(top()==state&&state->field->getText()=="Aquanaut1"&&state->changes==1&&state->entered==1&&state->returned==1,"Done applies once through the field callback");initTop();button(joy,PadStart,0);tick();tick();
 state->field->setFocus(true);button(joy,PadA,1);tick();keyboard=dynamic_cast<ControllerKeyboardState*>(top());require(keyboard,"keyboard can reopen");initTop();button(joy,PadA,0);tick();tick();
 (keyboard->*member(Edit{}))->setText("Discard this");button(joy,PadB,1);tick();require(top()==state&&state->field->getText()=="Aquanaut1","Cancel preserves original text");initTop();button(joy,PadB,0);tick();tick();
 state->field->setConstraint(TEC_NUMERIC_POSITIVE);require(!state->field->acceptControllerText("-8",false),"numeric constraints reject signs");require(state->field->acceptControllerText("123",false),"numeric constraints accept digits");require(!state->field->acceptControllerText(std::string(300,'1'),false),"field width rejects oversized draft");
 state->field->setConstraint(TEC_NONE);require(state->field->acceptControllerText("Caf\xc3\xa9",false),"existing Unicode field input preserved");
 state->capture=true;tick();tick();axis(joy,1,-22000);tick();require(controllerAxis(1)<-.4,"forward analog movement");
 // A second pad can already be present when the playing pad disconnects.
 int second=attach(1,6,15,0);require(second>device&&mapped(second),"second virtual gamepad");
 void *replacement=open(second);require(replacement,"open replacement pad");
 axis(replacement,4,-32768);axis(replacement,5,-32768);axis(replacement,1,24000);
 detach(device);tick();require(controllerAxis(1)==0,"hot-unplug immediately clears movement");close(joy);
 tick();require(controllerAxis(1)==0,"replacement must return to neutral before taking control");
 axis(replacement,1,0);tick();axis(replacement,1,24000);tick();require(controllerAxis(1)>.5,"replacement resumes after neutral");
 detach(second-1);tick();close(replacement);require(controllerAxis(1)==0,"last unplug clears movement");
 double x=.1,y=.1;controllerDeadzone(x,y,.18);require(x==0&&y==0,"radial deadzone stops drift");x=y=1;controllerDeadzone(x,y,.18);require(std::abs(std::sqrt(x*x+y*y)-1)<1e-9,"diagonal speed normalized");
 closeControllers();
 // An actual loaded TFTD battle checks the input hooks beyond the generic screen.
 Options::fpsStartInFirstPerson=false;Options::fpsIso=true;Options::fpsIsoArt=0;Options::fpsIsoEffects=true;Options::fpsIsoResolution=1;Options::fpsIsoFlight=0;
 Options::fpsRenderer=1;Options::fpsTrueColor=true;Options::fpsCommandFeed=false;Options::fpsMapCamera=0;
 auto *saved=new SavedGame;game.setSavedGame(saved);saved->load("test1.sav",game.getMod(),game.getLanguage());
 auto *battle=saved->getSavedBattle();battle->loadMapResources(game.getMod());
 auto *bs=new BattlescapeState;game.setState(bs);battle->setBattleState(bs);initTop();
 auto *mode=bs->*member(Mode{});
 device=attach(1,6,15,0);joy=open(device);axis(joy,4,-32768);axis(joy,5,-32768);
 tick();tick();bs->think();auto selectedUnit=battle->getSelectedUnit();button(joy,PadLB,1);tick();bs->think();require(battle->getSelectedUnit()!=selectedUnit,"left shoulder selects previous soldier without a keyboard binding");button(joy,PadLB,0);tick();bs->think();const double oldTurn=mode->*member(Turn{});button(joy,PadLeft,1);tick();bs->think();
 require(mode->*member(Turn{})==oldTurn+90,"3DIso D-pad matches left HUD arrow");button(joy,PadLeft,0);tick();bs->think();
 button(joy,PadBack,1);tick();bs->think();require(mode->isActive(),"Back switches actual battle into first person");button(joy,PadBack,0);tick();tick();
 button(joy,PadR3,1);tick();bs->think();require(!bs->wantsMouseCapture(),"R3 releases first-person pointer");button(joy,PadR3,0);tick();tick();
 button(joy,PadR3,1);tick();bs->think();require(bs->wantsMouseCapture(),"R3 restores first-person look");button(joy,PadR3,0);tick();tick();
 button(joy,PadBack,1);tick();bs->think();require(!mode->isActive(),"Back returns to Display-resolution 3DIso");button(joy,PadBack,0);tick();tick();
 game.getScreen()->clear();bs->blit();game.getScreen()->flip();game.getScreen()->screenshot("controller-3diso.png");
 detach(device);close(joy);closeControllers();SDL_UnloadObject(lib);std::cout<<"CONTROLLER_INTEGRATION_OK"<<std::endl;
 }catch(const std::exception &e){std::cerr<<"FAIL "<<e.what()<<std::endl;return 1;}return 0;}
