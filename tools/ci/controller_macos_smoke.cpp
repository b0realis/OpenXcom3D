#include "FirstPerson/FirstPersonApi.h"
#include "FirstPerson/FirstPersonController.h"
#include "FirstPerson/ControllerKeyboardState.h"
#include "FirstPerson/FirstPersonMode.h"
#include "FirstPerson/FirstPersonMapState.h"
#include "Battlescape/TurnDiaryState.h"
#include "Battlescape/Camera.h"
#include "Battlescape/Map.h"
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
struct Deck {friend auto member(Deck);};template struct Access<Deck,&FirstPersonMode::_deck>;
struct FreeCam {friend auto member(FreeCam);};template struct Access<FreeCam,&FirstPersonMode::_isoFree>;
struct Light {friend auto member(Light);};template struct Access<Light,&FirstPersonMode::_flashlightOn>;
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
 bool ready=false;
 require(!controllerVideoSkip(&game,ready)&&ready,"intro arms on a neutral pad");
 button(joy,PadStart,1);SDL_PumpEvents();
 require(controllerVideoSkip(&game,ready)&&!controllerVideoSkip(&game,ready),"Menu skips intro only once");
 button(joy,PadStart,0);tick();tick();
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
 Options::fpsControllerProfile=2;tick();tick();bs->think();
 auto &deck=mode->*member(Deck{});
 auto settle=[&](){bs->think();tick();tick();};
 auto key=[&](SDLKey code,bool down){
  SDL_Event e={};e.type=down?SDL_KEYDOWN:SDL_KEYUP;e.key.keysym.sym=code;
  e.key.state=down?SDL_PRESSED:SDL_RELEASED;game.dispatchControllerEvent(e);tick();
 };
 auto camera=bs->getMap()->getCamera();
 const double beforeFlick=mode->*member(Turn{});
 axis(joy,0,-30000);tick();bs->think();tick();bs->think();
 require(mode->*member(Turn{})==beforeFlick+90,"left stick turns once while held");
 axis(joy,0,0);tick();axis(joy,0,30000);tick();bs->think();
 require(mode->*member(Turn{})==beforeFlick,"right flick turns back");
 axis(joy,0,0);tick();camera->setViewLevel(0);
 axis(joy,1,-30000);tick();tick();require(camera->getViewLevel()==1,"up flick changes one level");
 axis(joy,1,0);tick();axis(joy,1,30000);tick();require(camera->getViewLevel()==0,"down flick returns a level");
 axis(joy,1,0);tick();settle();
 Options::fpsTacticalMapIso=false;
 auto gripMap=[&](){
  key(SDLK_m,true);require(dynamic_cast<FirstPersonMapState*>(top())!=nullptr,"L4 opens tactical map");initTop();
  key(SDLK_m,false);tick();key(SDLK_m,true);require(top()==bs,"L4 closes tactical map");
  initTop();key(SDLK_m,false);settle();
 };
 gripMap();
 pressPad(PadL3);settle();require(mode->*member(FreeCam{}),"L3 enables FREE");
 const auto beforePan=camera->getMapOffset();
 axis(joy,0,30000);for(int i=0;i<5;++i){tick();bs->think();}
 require(camera->getMapOffset()!=beforePan&&mode->*member(Turn{})==beforeFlick,"FREE left stick pans without turning");
 axis(joy,0,0);tick();
 pressPad(PadL3);settle();require(!(mode->*member(FreeCam{})),"L3 exits FREE");
 auto actor=battle->getSelectedUnit();
 pressPad(PadStart);settle();require(mode->isActive()&&battle->getSelectedUnit()==actor,"Menu enters selected soldier");
 pressPad(PadR3);settle();require(!bs->wantsMouseCapture(),"Deck R3 releases cursor");
 pressPad(PadR3);settle();require(bs->wantsMouseCapture(),"Deck R3 restores look");
 button(joy,PadBack,1);tick();SDL_Delay(215);tick();axis(joy,3,30000);tick();
 require(deck.wheel&&deck.sector==4&&controllerAxis(3)==0,"View wheel consumes stick motion");
 game.getScreen()->clear();bs->blit();game.getScreen()->flip();game.getScreen()->screenshot("deck-wheel.png");
 const bool light=mode->*member(Light{});
 button(joy,PadA,1);tick();tick();
 require(!deck.wheel&&(mode->*member(Light{}))!=light&&!controllerButton(PadA),"wheel activates once without leaking A");
 button(joy,PadA,0);axis(joy,3,0);button(joy,PadBack,0);tick();tick();
 key(SDLK_SEMICOLON,true);require(deck.wheel&&deck.sector==-1,"touch opens wheel in neutral");
 const SDLKey cardinals[]={SDLK_LEFTBRACKET,SDLK_PERIOD,SDLK_RIGHTBRACKET,SDLK_COMMA};
 for (int i=0;i<4;i++) {
  key(cardinals[i],true);
  require(deck.sector==i*2&&!controllerAxis(3),"pad cardinal selects its own sector without look");
  key(cardinals[(i+1)%4],true);
  require(deck.sector==i*2+1&&!controllerAxis(2),"pad diagonal selects the next sector without look");
  key(cardinals[i],false);key(cardinals[(i+1)%4],false);
 }
 key(SDLK_SEMICOLON,false);require(!deck.wheel,"lifting cancels");tick();
 key(SDLK_RIGHTBRACKET,true);
 require(deck.wheel&&deck.sector==4,"direction opens wheel even if touch was missed");
 pressPad(PadBack);require(!deck.wheel&&(mode->*member(Light{}))==light,"pad click confirms once");
 key(SDLK_RIGHTBRACKET,false);tick();tick();
 key(SDLK_f,true);key(SDLK_f,false);require((mode->*member(Light{}))!=light,"R4 toggles flashlight");
 key(SDLK_c,true);key(SDLK_c,false);tick();require(!bs->wantsMouseCapture(),"L5 releases cursor");
 key(SDLK_c,true);key(SDLK_c,false);tick();require(bs->wantsMouseCapture(),"L5 restores look");
 gripMap();
 key(SDLK_F10,true);require(dynamic_cast<TurnDiaryState*>(top())!=nullptr,"R5 opens hit history");
 initTop();key(SDLK_F10,false);tick();pressPad(PadBack);require(top()==bs,"View closes log");
 initTop();settle();
 pressPad(PadL3);settle();require(!mode->isActive()&&(mode->*member(FreeCam{})),"L3 enters free map from FPS");
 pressPad(PadL3);settle();pressPad(PadStart);settle();pressPad(PadStart);settle();
 require(!mode->isActive()&&battle->getSelectedUnit()==actor,"Menu returns to same soldier");
 key(SDLK_SEMICOLON,true);controllerPhysicalEvent(lost);tick();require(!deck.wheel&&!deck.touch,"focus loss clears wheel");tick();
 pressPad(PadBack);require(top()!=bs,"View tap opens the menu");initTop();tick();tick();
 pressPad(PadBack);require(top()==bs,"View closes the menu via Escape");initTop();tick();tick();
 Options::fpsControllerProfile=1;tick();tick();require(!deckProfile(),"explicit standard layout wins");
 detach(device);close(joy);closeControllers();SDL_UnloadObject(lib);std::cout<<"CONTROLLER_INTEGRATION_OK"<<std::endl;
 }catch(const std::exception &e){std::cerr<<"FAIL "<<e.what()<<std::endl;return 1;}return 0;}
