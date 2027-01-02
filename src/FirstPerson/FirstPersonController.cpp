#include <SDL.h>
#if !SDL_VERSION_ATLEAST(2, 0, 0)
// GPL-3.0-or-later. SDL2 GameController input, also in the SDL 1.2 engine.
#include "FirstPersonController.h"
#include "FirstPersonMode.h"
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
#include <cstdlib>
#include <cstring>
#include <string>

namespace OpenXcom
{
namespace FirstPerson
{
bool deckProfile()
{
    static const bool onDeck = [] {
        const char *launcher = std::getenv("OXC3D_DECK_PROFILE");
        const char *steam = std::getenv("SteamDeck");
        return (launcher && *launcher == '1') || (steam && *steam == '1');
    }();
    return Options::fpsController && (Options::fpsControllerProfile == 2 ||
        (Options::fpsControllerProfile == 0 && onDeck));
}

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
    const char *(*deviceName)(int) = nullptr;
    int (*sensorEnable)(void*, int, int) = nullptr;
    int (*sensorRead)(void*, int, float*, int) = nullptr;
    bool gyroRequested = false, gyroReady = false;
    Uint32 scan = 0;

    template<class T> bool symbol(T &target, const char *symbolName)
    {
        target = reinterpret_cast<T>(SDL_LoadFunction(library, symbolName));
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
        // Optional in older SDL2 runtimes. Basic gamepad support stands alone.
        symbol(deviceName, "SDL_GameControllerNameForIndex");
        symbol(sensorEnable, "SDL_GameControllerSetSensorEnabled");
        symbol(sensorRead, "SDL_GameControllerGetSensorData");
        // SDL_INIT_GAMECONTROLLER also initializes its joystick dependency, reference counted.
        initialized = init(0x00002000u) == 0;
        if (!initialized) { Log(LOG_WARNING) << "Controller support: could not initialize gamepads."; }
        return initialized;
    }

    void motion(double *degrees)
    {
        constexpr int gyro = 2; // SDL_SENSOR_GYRO, radians per second
        if (!pad || !sensorEnable || !sensorRead) return;
        if (gyroRequested != Options::fpsControllerGyro)
        {
            gyroRequested = Options::fpsControllerGyro;
            gyroReady = sensorEnable(pad, gyro, gyroRequested) == 0 && gyroRequested;
            if (gyroRequested && !gyroReady)
                Log(LOG_INFO) << "Controller gyro unavailable. Use Steam Input gyro as mouse on a virtual gamepad.";
        }
        float rate[3] = {};
        if (!gyroReady || sensorRead(pad, gyro, rate, 3) != 0) return;
        const double sensitivity = 57.29578 * std::clamp(Options::fpsControllerGyroSpeed, 1, 20) / 5.0;
        for (int i = 0; i < 2; ++i)
        {
            const float value = rate[1-i];
            if (std::isfinite(value) && std::abs(value) > 0.015f) degrees[i] = -value * sensitivity;
        }
    }

    bool read(PadSample &sample, Uint32 ticks)
    {
        if (!load()) return false;
        update();
        if (pad && !attached(pad))
        {
            // Report the disconnect even if another pad is already attached.
            // The new pad must pass the same neutral check as a fresh connection.
            close(pad); pad = nullptr; scan = 0;
            gyroReady = gyroRequested = false;
            return false;
        }
        if (!pad && (!scan || ticks - scan >= 1000))
        {
            scan = ticks;
            const int n = count();
            const bool preferSteam = deckProfile() && deviceName && n > 1;
            for (int pass = preferSteam ? 0 : 1; pass < 2 && !pad; ++pass)
            for (int i = 0; i < n; ++i)
            {
                if (!mapped(i)) continue;
                const char *label = preferSteam ? deviceName(i) : nullptr;
                if (!pass && (!label || (!std::strstr(label, "Steam Virtual") && !std::strstr(label, "Xbox 360")))) continue;
                if ((pad = open(i)))
                {
                    Log(LOG_INFO) << "Controller connected: " << name(pad) << (deckProfile() ? " (Steam Deck layout)" : " (Gamepad layout)");
                    break;
                }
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

// The platform's own on-screen keyboard, through SDL2: on the Steam Deck Steam's (SDL2 asks Steam for it as text input
// starts, see SDL_x11keyboard.c), with no physical keyboard on Wayland the desktop's. SDL2 would open it when text input
// starts, but sdl12-compat starts it once, before the game's window is there: never. So it is opened here for each text
// field that takes the keys (the save's name, a base's, a soldier's, a quick search...) and shut after; our own
// controller keyboard then stays shut (the Deck's is the one its players know, typed on by touch, the trackpads or the
// pad). Elsewhere SDL2 has none, and our own opens as before (see controllerFrame). Only SDL2's calls without arguments
// or with strings cross here.
struct ScreenKeyboardApi
{
    void *library = nullptr;
    bool attempted = false, loaded = false;
    int (*has)() = nullptr; // (SDL_bool)
    void (*start)() = nullptr;
    void (*stop)() = nullptr;
    const char *(*getHint)(const char*) = nullptr;
    int (*setHint)(const char*, const char*) = nullptr;

    template<class T> bool symbol(T &target, const char *symbolName)
    {
        target = reinterpret_cast<T>(SDL_LoadFunction(library, symbolName));
        return target != nullptr;
    }

    bool load()
    {
        if (attempted) return loaded;
        attempted = true;
#ifdef _WIN32
        const char *libraries[] = { "SDL2.dll" };
#elif defined(__APPLE__)
        const char *libraries[] = { "@rpath/libSDL2-2.0.0.dylib", "libSDL2-2.0.0.dylib" };
#else
        const char *libraries[] = { "libSDL2-2.0.so.0", "libSDL2.so" };
#endif
        for (auto path : libraries) if ((library = SDL_LoadObject(path))) break;
        loaded = library && symbol(has, "SDL_HasScreenKeyboardSupport") && symbol(start, "SDL_StartTextInput") &&
            symbol(stop, "SDL_StopTextInput") && symbol(getHint, "SDL_GetHint") && symbol(setHint, "SDL_SetHint");
        return loaded;
    }

    /// Opens it (text input started again: SDL2 shows the keyboard then), one line: Enter types and shuts it.
    void open()
    {
        setHint("SDL_RETURN_KEY_HIDES_IME", "1");
        start();
    }

    /// Shuts it: text input stopped (SDL2 hides the keyboard then) and started again with the keyboard held back, as
    /// SDL2 does as it starts: sdl12-compat's typed characters come from text input.
    void close()
    {
        stop();
        const char *was = getHint("SDL_ENABLE_SCREEN_KEYBOARD");
        const std::string kept = was ? was : "";
        setHint("SDL_ENABLE_SCREEN_KEYBOARD", "0");
        start();
        setHint("SDL_ENABLE_SCREEN_KEYBOARD", was ? kept.c_str() : nullptr);
    }
} screenKeyboard;

const State *screenKeyboardState = nullptr;
const TextEdit *screenKeyboardFor = nullptr;

/// The platform's on-screen keyboard (see ScreenKeyboardApi) for the text field the screen has taking the keys, if any:
/// opened as one does, shut as it no longer does (or another does). Does it serve that field?
bool screenKeyboardFrame(State *state)
{
    TextEdit *text = dynamic_cast<ControllerKeyboardState*>(state) ? nullptr : state->getFocusedTextEdit();
    if (text != screenKeyboardFor || state != screenKeyboardState)
    {
        if (screenKeyboardFor)
        {
            screenKeyboard.close();
            screenKeyboardFor = nullptr; screenKeyboardState = nullptr;
        }
        if (text && screenKeyboard.load() && screenKeyboard.has())
        {
            screenKeyboard.open();
            screenKeyboardFor = text; screenKeyboardState = state;
        }
    }
    return text && text == screenKeyboardFor;
}

PadSample previous;
std::array<double, 4> analog{};
std::array<double, 2> rotation{};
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

// Movie playback runs outside Game::run. Ignore stick drift and require a
// fresh press so that a held trigger cannot skip two screens.
bool controllerVideoSkip(Game *game, bool &ready)
{
    PadSample pad;
    if (!Options::fpsController || !game || !game->getMod() || !hasOptionsTab(game->getMod()) ||
        !(SDL_GetAppState() & SDL_APPINPUTFOCUS) || !api.read(pad, SDL_GetTicks()))
    {
        ready = false;
        return false;
    }
    const bool down = pad.buttons[PadStart] || pad.buttons[PadA] || pad.buttons[PadB] ||
        pad.buttons[PadLT] || pad.buttons[PadRT];
    const bool skip = ready && down;
    ready = !down;
    armed = false;
    owner = nullptr;
    return skip;
}

double controllerGyro(int axis)
{
    return axis >= 0 && axis < 2 ? rotation[axis] : 0;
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
    rotation.fill(0);
    if (screenKeyboardFor) screenKeyboard.close();
    screenKeyboardFor = nullptr; screenKeyboardState = nullptr;
    if (screenKeyboard.library) SDL_UnloadObject(screenKeyboard.library);
    screenKeyboard = ScreenKeyboardApi{};
    analog.fill(0); heldButtons.fill(false);
    if (api.pad) api.close(api.pad);
    if (api.initialized) api.quit(0x00002000u);
    if (api.library) SDL_UnloadObject(api.library);
    api = ControllerApi{};
    owner = nullptr; armed = usingPad = false; previous = PadSample{}; lastTick = 0;
}

void controllerPhysicalEvent(const SDL_Event &event, State *state)
{
    if (event.type == SDL_KEYDOWN || event.type == SDL_MOUSEBUTTONDOWN) usingPad = false;
    // Game::run may stop calling controllerFrame completely while paused in the background.
    // Clear here too, so returning with a stick/trigger held still requires a neutral pad.
    if (event.type == SDL_ACTIVEEVENT && !event.active.gain &&
        (event.active.state & (SDL_APPINPUTFOCUS | SDL_APPACTIVE)))
    {
        rotation.fill(0); analog.fill(0); heldButtons.fill(false);
        owner = nullptr; armed = usingPad = false; previous = PadSample{}; lastTick = 0;
        pointerRemainderX = pointerRemainderY = wheelRemainder = 0;
        // A release can arrive before the next controller frame, even when
        // using Shift+Q with controller support disabled.
        if (auto *mode = FirstPersonMode::controllerMode(dynamic_cast<BattlescapeState*>(state)))
            mode->resetDeck();
    }
}

void controllerFrame(Game *game, State *state)
{
    const bool screenKeyboardShown = screenKeyboardFrame(state); // (with or without controller support)
    rotation.fill(0); analog.fill(0); heldButtons.fill(false);
    auto *battle = dynamic_cast<BattlescapeState*>(state);
    auto *mode = FirstPersonMode::controllerMode(battle);
    const bool deck = deckProfile();
    const Uint32 now = SDL_GetTicks();
    const double elapsed = lastTick ? std::min((now - lastTick) / 1000.0, 0.05) : 0;
    lastTick = now;
    PadSample sample;
    const Uint8 focus = SDL_APPINPUTFOCUS | SDL_APPACTIVE;
    const bool focused = (SDL_GetAppState() & focus) == focus;
    // (not on the loading screen: its thread is making the game's mod while this frame runs)
    if (!Options::fpsController || dynamic_cast<StartState*>(state) || !game->getMod() || !hasOptionsTab(game->getMod()) || !focused || !api.read(sample, now))
    {
        // A desktop wheel also works with no controller connected. Losing
        // focus still clears every held button and pending command.
        if (mode && (!focused || !mode->desktopWheel())) mode->resetDeck();
        owner = nullptr; armed = false; previous = PadSample{}; usingPad = false; return;
    }
    if (mode && mode->desktopWheel()) { armed = false; previous = sample; return; }
    const bool capture = state->wantsMouseCapture();
    static bool deckWasActive = false;
    if (owner != state || captured != capture || deckWasActive != deck)
    {
        if (mode) mode->resetDeck();
        deckWasActive = deck;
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
    if (usingPad && !screenKeyboardShown) // (the platform's own keyboard serving the field instead, see ScreenKeyboardApi)
    {
        if (auto text = state->getFocusedTextEdit())
        {
            text->setFocus(false);
            game->pushState(new ControllerKeyboardState(state, text));
            previous = sample; return;
        }
    }
    auto pressed = [&](int b) { return sample.buttons[b] && !previous.buttons[b]; };
    if (deck && mode && mode->deckInput(sample, previous, now, usingPad))
    {
        // Never leak the confirm gesture into a shot or the next popup.
        previous = sample;
        return;
    }
    if (battle) heldButtons = sample.buttons;
    if (capture && sample.buttons[PadLT]) api.motion(rotation.data());
    const bool deckMap = deck && mode && !mode->isActive();
    if (capture || (deckMap && mode->deckFreeCamera())) analog = sample.axes;
    else
    {
        // Logical-screen speed is independent of Display resolution and Retina scaling.
        const double speed = 45.0 * std::clamp(Options::fpsControllerPointerSpeed, 1, 20);
        // On the Deck map the left stick already steps floors and headings.
        // Send the right stick through the same pointer path as menu input.
        const int pointerAxis = deckMap ? 2 : 0;
        double x = sample.axes[pointerAxis], y = sample.axes[pointerAxis + 1];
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
        if (!deckMap) wheelRemainder += sample.axes[3] * 9 * elapsed;
        if (std::abs(wheelRemainder) >= 1)
        {
            tap(game, state, 0, wheelRemainder > 0 ? SDL_BUTTON_WHEELDOWN : SDL_BUTTON_WHEELUP);
            wheelRemainder -= wheelRemainder > 0 ? 1 : -1;
        }
    }
    if (deck && mode && pressed(PadStart)) mode->toggleView();
    else if (pressed(PadStart) || (deck && pressed(PadBack))) tap(game, state, SDLK_ESCAPE);
    else if (pressed(PadBack) && battle) tap(game, state, Options::keyBattleFirstPerson);
    else if (pressed(PadR3) && battle) tap(game, state, Options::keyFpsMouseMode);
    else if (pressed(PadY) && battle) tap(game, state, Options::keyBattleInventory);
    else if (pressed(PadX) && capture) tap(game, state, Options::keyBattleReload);
    else if (deck && mode && !mode->isActive() && pressed(PadX)) tap(game, state, Options::keyBattleKneel);
    else if (pressed(PadB)) tap(game, state, capture ? Options::keyBattleKneel : SDLK_ESCAPE);
    else if (pressed(PadL3) && capture) tap(game, state, Options::keyFpsJump);
    else if (pressed(PadLB) && battle) battle->btnPrevSoldierClick(nullptr); // OXCE leaves its keyboard binding empty by default.
    else if (pressed(PadRB) && battle) tap(game, state, Options::keyBattleNextUnit);
    else if (pressed(PadUp) && battle) tap(game, state, capture ? Options::keyFpsUp : Options::keyBattleLevelUp);
    else if (pressed(PadDown) && battle) tap(game, state, capture ? Options::keyFpsDown : Options::keyBattleLevelDown);
    else if (pressed(PadLeft) && capture) tap(game, state, Options::keyBattleUseLeftHand);
    else if (pressed(PadRight) && capture) tap(game, state, Options::keyBattleUseRightHand);
    else if (deck && pressed(PadA) && capture) tap(game, state, Options::keyFpsJump);
    else if (pressed(PadA) || pressed(PadRT)) tap(game, state, 0, SDL_BUTTON_LEFT);
    else if (pressed(PadLT) || (!capture && pressed(PadX))) tap(game, state, 0, SDL_BUTTON_RIGHT);
    // A button can open a popup or release the cursor during this frame.
    if (!game->isState(state) || state->wantsMouseCapture() != capture) { rotation.fill(0); analog.fill(0); heldButtons.fill(false); }
    previous = sample;
}
}
}

#endif
