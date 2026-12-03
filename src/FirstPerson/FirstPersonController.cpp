#include <SDL.h>
#if !SDL_VERSION_ATLEAST(2, 0, 0)
// GPL-3.0-or-later. SDL2 GameController input, also in the SDL 1.2 engine.
#include "FirstPersonController.h"
#include "ControllerKeyboardState.h"
#include "FirstPersonApi.h"
#include "../Engine/Action.h"
#include "../Engine/Game.h"
#include "../Engine/Logger.h"
#include "../Engine/Options.h"
#include "../Engine/Screen.h"
#include "../Interface/TextEdit.h"
#include "../Battlescape/BattlescapeState.h"
#include "../Menu/StartState.h"
#include <SDL_loadso.h>
#include <algorithm>
#include <cmath>

namespace OpenXcom
{
namespace FirstPerson
{
namespace
{
// Only opaque handles and SDL2's stable scalar ABI cross this boundary. In particular, never
// pass an SDL 1.2 event, surface, joystick or RWops to SDL2 (their layouts differ).
struct ControllerApi
{
    void *library = nullptr, *pad = nullptr;
    bool attempted = false, initialized = false;
    int (*init)(Uint32) = nullptr;
    void (*quit)(Uint32) = nullptr;
    int (*count)() = nullptr;
    int (*mapped)(int) = nullptr;
    void *(*open)(int) = nullptr;
    void (*close)(void*) = nullptr;
    void (*update)() = nullptr;
    int (*attached)(void*) = nullptr;
    Sint16 (*axis)(void*, int) = nullptr;
    Uint8 (*button)(void*, int) = nullptr;
    const char *(*name)(void*) = nullptr;
    Uint32 scan = 0;

    template<class T> bool symbol(T &target, const char *name)
    {
        target = reinterpret_cast<T>(SDL_LoadFunction(library, name));
        return target != nullptr;
    }

    bool load()
    {
        if (attempted) return initialized;
        attempted = true;
#ifdef _WIN32
        const char *libraries[] = { "SDL2.dll" };
#elif defined(__APPLE__)
        const char *libraries[] = { "@rpath/libSDL2-2.0.0.dylib", "libSDL2-2.0.0.dylib" };
#else
        const char *libraries[] = { "libSDL2-2.0.so.0", "libSDL2.so" };
#endif
        for (auto path : libraries) if ((library = SDL_LoadObject(path))) break;
        if (!library || !symbol(init, "SDL_InitSubSystem") || !symbol(quit, "SDL_QuitSubSystem") ||
            !symbol(count, "SDL_NumJoysticks") || !symbol(mapped, "SDL_IsGameController") ||
            !symbol(open, "SDL_GameControllerOpen") || !symbol(close, "SDL_GameControllerClose") ||
            !symbol(update, "SDL_GameControllerUpdate") || !symbol(attached, "SDL_GameControllerGetAttached") ||
            !symbol(axis, "SDL_GameControllerGetAxis") || !symbol(button, "SDL_GameControllerGetButton") ||
            !symbol(name, "SDL_GameControllerName"))
        {
            Log(LOG_WARNING) << "Controller support: SDL2 GameController API unavailable.";
            return false;
        }
        // SDL_INIT_GAMECONTROLLER also initializes its joystick dependency, reference counted.
        initialized = init(0x00002000u) == 0;
        if (!initialized) { Log(LOG_WARNING) << "Controller support: could not initialize gamepads."; }
        return initialized;
    }

    bool read(PadSample &sample, Uint32 ticks)
    {
        if (!load()) return false;
        update();
        if (pad && !attached(pad)) { close(pad); pad = nullptr; scan = 0; }
        if (!pad && (!scan || ticks - scan >= 1000))
        {
            scan = ticks;
            for (int i = 0, n = count(); i < n; ++i)
                if (mapped(i) && (pad = open(i)))
                {
                    Log(LOG_INFO) << "Controller connected: " << name(pad);
                    break;
                }
        }
        if (!pad) return false;
        for (int i = 0; i < 15; ++i) sample.buttons[i] = button(pad, i) != 0;
        sample.buttons[PadLT] = axis(pad, 4) > 12000;
        sample.buttons[PadRT] = axis(pad, 5) > 12000;
        for (int i = 0; i < 4; ++i) sample.axes[i] = std::clamp(axis(pad, i) / 32767.0, -1.0, 1.0);
        for (int i = 0; i < 4; i += 2)
            controllerDeadzone(sample.axes[i], sample.axes[i + 1], std::clamp(Options::fpsControllerDeadzone, 5, 40) / 100.0);
        return true;
    }
} api;

PadSample previous;
std::array<double, 4> analog{};
std::array<bool, PadButtonCount> heldButtons{};
State *owner = nullptr;
bool armed = false, captured = false, usingPad = false;
Uint32 lastTick = 0;
double pointerRemainderX = 0, pointerRemainderY = 0, wheelRemainder = 0;

/// Tap events are delivered synchronously to one screen. A popup opening on the down event
/// cannot inherit the up event, nor can a held trigger fire again behind a menu.
void tap(Game *game, State *state, int key, int button = 0)
{
    if (!game->isState(state) || (!button && key == SDLK_UNKNOWN)) return;
    SDL_Event event = {};
    if (button)
    {
        int x, y; SDL_GetMouseState(&x, &y);
        event.type = SDL_MOUSEBUTTONDOWN;
        event.button.button = (Uint8)button;
        event.button.state = SDL_PRESSED;
        event.button.x = (Uint16)x; event.button.y = (Uint16)y;
    }
    else
    {
        event.type = SDL_KEYDOWN;
        event.key.state = SDL_PRESSED;
        event.key.keysym.sym = (SDLKey)key;
    }
    game->dispatchControllerEvent(event);
    if (!game->isState(state)) return;
    event.type = button ? SDL_MOUSEBUTTONUP : SDL_KEYUP;
    if (button) event.button.state = SDL_RELEASED;
    else event.key.state = SDL_RELEASED;
    game->dispatchControllerEvent(event);
}
}

bool PadSample::neutral() const
{
    return std::none_of(buttons.begin(), buttons.end(), [](bool down) { return down; }) &&
        std::none_of(axes.begin(), axes.end(), [](double axis) { return axis != 0; });
}

void controllerDeadzone(double &x, double &y, double deadzone)
{
    const double length = std::sqrt(x * x + y * y);
    if (length <= deadzone) { x = y = 0; return; }
    const double scale = (std::min(length, 1.0) - deadzone) / ((1.0 - deadzone) * length);
    x *= scale; y *= scale;
}

double controllerAxis(int axis)
{
    return axis >= 0 && axis < 4 ? analog[axis] : 0;
}

bool controllerButton(int button)
{
    return button >= 0 && button < PadButtonCount && heldButtons[button];
}

void closeControllers()
{
    analog.fill(0); heldButtons.fill(false);
    if (api.pad) api.close(api.pad);
    if (api.initialized) api.quit(0x00002000u);
    if (api.library) SDL_UnloadObject(api.library);
    api = ControllerApi{};
    owner = nullptr; armed = usingPad = false; previous = PadSample{}; lastTick = 0;
}

void controllerPhysicalEvent(const SDL_Event &event)
{
    if (event.type == SDL_KEYDOWN || event.type == SDL_MOUSEBUTTONDOWN) usingPad = false;
    // Game::run may stop calling controllerFrame completely while paused in the background.
    // Clear here too, so returning with a stick/trigger held still requires a neutral pad.
    if (event.type == SDL_ACTIVEEVENT && !event.active.gain &&
        (event.active.state & (SDL_APPINPUTFOCUS | SDL_APPACTIVE)))
    {
        analog.fill(0); heldButtons.fill(false); armed = usingPad = false;
    }
}

void controllerFrame(Game *game, State *state)
{
    analog.fill(0); heldButtons.fill(false);
    const Uint32 now = SDL_GetTicks();
    const double elapsed = lastTick ? std::min((now - lastTick) / 1000.0, 0.05) : 0;
    lastTick = now;
    PadSample sample;
    const bool focused = (SDL_GetAppState() & SDL_APPINPUTFOCUS) != 0;
    // (not on the loading screen: its thread is making the game's mod while this frame runs)
    if (!Options::fpsController || dynamic_cast<StartState*>(state) || !game->getMod() || !hasOptionsTab(game->getMod()) || !focused || !api.read(sample, now))
    {
        armed = false; previous = PadSample{}; usingPad = false; return;
    }
    const bool capture = state->wantsMouseCapture();
    if (owner != state || captured != capture)
    {
        owner = state; captured = capture; armed = false;
        pointerRemainderX = pointerRemainderY = wheelRemainder = 0;
    }
    // Require a neutral pad after focus changes, hotplug and menus: no stuck walking, clicks
    // on a newly opened dialog, or shots on reconnecting with the trigger still squeezed.
    if (!armed)
    {
        armed = sample.neutral(); previous = sample; return;
    }
    if (!sample.neutral()) usingPad = true;
    if (auto keyboard = dynamic_cast<ControllerKeyboardState*>(state))
    {
        keyboard->controller(sample, previous, now);
        previous = sample; return;
    }
    if (usingPad)
    {
        if (auto text = state->getFocusedTextEdit())
        {
            text->setFocus(false);
            game->pushState(new ControllerKeyboardState(state, text));
            previous = sample; return;
        }
    }
    auto pressed = [&](int b) { return sample.buttons[b] && !previous.buttons[b]; };
    const bool battle = dynamic_cast<BattlescapeState*>(state) != nullptr;
    if (battle) heldButtons = sample.buttons;
    if (capture) analog = sample.axes;
    else
    {
        // Logical-screen speed is independent of Display resolution and Retina scaling.
        const double speed = 45.0 * std::clamp(Options::fpsControllerPointerSpeed, 1, 20);
        double x = sample.axes[0], y = sample.axes[1];
        if (!battle)
        {
            x += 0.3 * (int(sample.buttons[PadRight]) - int(sample.buttons[PadLeft]));
            y += 0.3 * (int(sample.buttons[PadDown]) - int(sample.buttons[PadUp]));
        }
        pointerRemainderX += x * speed * elapsed * game->getScreen()->getXScale();
        pointerRemainderY += y * speed * elapsed * game->getScreen()->getYScale();
        const int dx = (int)pointerRemainderX, dy = (int)pointerRemainderY;
        pointerRemainderX -= dx; pointerRemainderY -= dy;
        if (dx || dy)
        {
            int px, py; SDL_GetMouseState(&px, &py);
            SDL_Surface *video = SDL_GetVideoSurface();
            if (video) SDL_WarpMouse((Uint16)std::clamp(px + dx, 0, video->w - 1), (Uint16)std::clamp(py + dy, 0, video->h - 1));
        }
        wheelRemainder += sample.axes[3] * 9 * elapsed;
        if (std::abs(wheelRemainder) >= 1)
        {
            tap(game, state, 0, wheelRemainder > 0 ? SDL_BUTTON_WHEELDOWN : SDL_BUTTON_WHEELUP);
            wheelRemainder -= wheelRemainder > 0 ? 1 : -1;
        }
    }
    if (pressed(PadStart)) tap(game, state, SDLK_ESCAPE);
    else if (pressed(PadBack) && battle) tap(game, state, Options::keyBattleFirstPerson);
    else if (pressed(PadR3) && battle) tap(game, state, Options::keyFpsMouseMode);
    else if (pressed(PadY) && battle) tap(game, state, Options::keyBattleInventory);
    else if (pressed(PadX) && capture) tap(game, state, Options::keyBattleReload);
    else if (pressed(PadB)) tap(game, state, capture ? Options::keyBattleKneel : SDLK_ESCAPE);
    else if (pressed(PadL3) && capture) tap(game, state, Options::keyFpsJump);
    else if (pressed(PadLB) && battle) static_cast<BattlescapeState*>(state)->btnPrevSoldierClick(nullptr); // OXCE leaves its keyboard binding empty by default.
    else if (pressed(PadRB) && battle) tap(game, state, Options::keyBattleNextUnit);
    else if (pressed(PadUp) && battle) tap(game, state, capture ? Options::keyFpsUp : Options::keyBattleLevelUp);
    else if (pressed(PadDown) && battle) tap(game, state, capture ? Options::keyFpsDown : Options::keyBattleLevelDown);
    else if (pressed(PadLeft) && capture) tap(game, state, Options::keyBattleUseLeftHand);
    else if (pressed(PadRight) && capture) tap(game, state, Options::keyBattleUseRightHand);
    else if (pressed(PadA) || pressed(PadRT)) tap(game, state, 0, SDL_BUTTON_LEFT);
    else if (pressed(PadLT) || (!capture && pressed(PadX))) tap(game, state, 0, SDL_BUTTON_RIGHT);
    // A button can open a popup or release the cursor during this frame.
    if (!game->isState(state) || state->wantsMouseCapture() != capture) { analog.fill(0); heldButtons.fill(false); }
    previous = sample;
}
}
}

#endif
