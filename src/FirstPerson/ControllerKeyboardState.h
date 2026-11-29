#pragma once
// GPL-3.0-or-later. A controller-operable keyboard for the engine's TextEdit fields.
#include "../Engine/State.h"
#include "FirstPersonController.h"
#include <vector>

namespace OpenXcom
{
class TextEdit;
class Text;
class TextButton;
class ControllerKeyboardState : public State
{
    TextEdit *_target, *_edit;
    Text *_hint;
    std::vector<TextButton*> _keys;
    int _selected = 0, _direction = -1;
    Uint32 _repeat = 0;
    bool _upper = false, _symbols = false;
    void refresh();
    void press(int index);
    void keyClick(Action *action);
    void editKey(int key, unsigned character = 0);
    void done();
    void cancel();
public:
    ControllerKeyboardState(State *owner, TextEdit *target);
    void handle(Action *action) override;
    void controller(const FirstPerson::PadSample &now, const FirstPerson::PadSample &before, Uint32 ticks);
};
}
