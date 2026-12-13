#pragma once
// GPL-3.0-or-later. Native, mapped gamepad input shared by all game screens.
#include <array>
#include <SDL.h>

namespace OpenXcom
{
class Game;
class State;
namespace Options
{
extern bool fpsController, fpsControllerInvertY, fpsControllerHints, fpsControllerGyro;
extern int fpsControllerDeadzone, fpsControllerPointerSpeed, fpsControllerLookSpeed, fpsControllerProfile, fpsControllerGyroSpeed;
}
namespace FirstPerson
{
// SDL's standard Xbox-position layout; PlayStation uses Cross/Circle/Square/Triangle.
enum PadButton { PadA, PadB, PadX, PadY, PadBack, PadGuide, PadStart, PadL3, PadR3,
    PadLB, PadRB, PadUp, PadDown, PadLeft, PadRight, PadLT, PadRT, PadButtonCount };
struct PadSample
{
    std::array<bool, PadButtonCount> buttons{};
    std::array<double, 4> axes{};
    bool neutral() const;
};
/// Radial deadzone with continuous output, without accelerating diagonal input.
void controllerDeadzone(double &x, double &y, double deadzone);
/// First-person analog input; zero outside the focused, captured battle screen.
#if SDL_VERSION_ATLEAST(2, 0, 0)
// The separate Quest/Android engine patch has its own VR controls and no desktop input hook.
inline double controllerAxis(int) { return 0; }
inline bool controllerButton(int) { return false; }
inline bool deckProfile() { return false; }
inline double controllerGyro(int) { return 0; }
inline bool controllerVideoSkip(Game *, bool &) { return false; }
#else
double controllerAxis(int axis);
bool controllerButton(int button);
bool deckProfile();
double controllerGyro(int axis);
bool controllerVideoSkip(Game *game, bool &armed);
#endif
}
}
