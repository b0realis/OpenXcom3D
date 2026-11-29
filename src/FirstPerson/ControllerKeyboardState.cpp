#include <SDL.h>
#if !SDL_VERSION_ATLEAST(2, 0, 0)
// GPL-3.0-or-later. Text entry without Steam or a physical keyboard.
#include "ControllerKeyboardState.h"
#include "../Engine/Action.h"
#include "../Engine/Game.h"
#include "../Engine/Options.h"
#include "../Interface/Text.h"
#include "../Interface/TextEdit.h"
#include "../Interface/TextButton.h"
#include <algorithm>
#include <cctype>

namespace OpenXcom
{
namespace
{
// Four ten-key rows, followed by two rows of editing commands. The OS keyboard can still
// enter any character supported by the game; the compact controller layout is Latin.
const char *letters = "1234567890qwertyuiopasdfghjkl;zxcvbnm,./";
const char *symbols = "!@#$%^&*()[]{}<>+-=_\\|:;\"'`~?/,.*0123456789";
const char *commands[] = { "Shift", "123/#", "Space", "Back", "Del", "Left", "Right", "Home", "End", "Done" };
}

ControllerKeyboardState::ControllerKeyboardState(State *, TextEdit *target) : _target(target)
{
    // A full screen uses its own canvas/palette; Display-resolution 3DIso cannot paint over it.
    SDL_Color palette[256] = {};
    for (int shade = 0; shade < 16; ++shade)
    {
        const int light = 255 - shade * 14;
        palette[16 + shade] = { (Uint8)light, (Uint8)light, (Uint8)light, 0 };
        palette[32 + shade] = { (Uint8)(light / 4), (Uint8)(light / 2), (Uint8)(light * 3 / 4), 0 };
        palette[48 + shade] = { (Uint8)light, (Uint8)(light * 3 / 4), (Uint8)(light / 4), 0 };
    }
    setCustomPalette(palette, 48);
    const int x = (Options::baseXResolution - 320) / 2, y = (Options::baseYResolution - 200) / 2;
    auto background = new Surface(320, 200, x, y);
    add(background);
    SDL_Rect box = { 0, 0, 320, 200 };
    background->drawRect(&box, 45);
    auto title = new Text(304, 12, x + 8, y + 5);
    add(title); title->setColor(16); title->setAlign(ALIGN_CENTER); title->setText("Controller keyboard");
    _edit = new TextEdit(this, 300, 18, x + 10, y + 20);
    add(_edit); _edit->setColor(16); _edit->setText(target->getText());
    _edit->setConstraint(target->getConstraint());
    _edit->setFocus(true, false);
    for (int i = 0; i < 50; ++i)
    {
        const bool editing = i >= 40;
        const int col = editing ? (i - 40) % 5 : i % 10;
        const int row = editing ? 4 + (i - 40) / 5 : i / 10;
        auto key = new TextButton(editing ? 58 : 28, 19, x + 10 + col * (editing ? 60 : 30), y + 43 + row * 21);
        add(key); key->onMouseClick((ActionHandler)&ControllerKeyboardState::keyClick);
        _keys.push_back(key);
    }
    _hint = new Text(304, 25, x + 8, y + 173);
    add(_hint); _hint->setColor(16); _hint->setAlign(ALIGN_CENTER); _hint->setWordWrap(true);
    _hint->setText("Stick/D-pad: select  A/Cross: type  X/Square: erase\nY/Triangle: shift  Start: done  B/Circle: cancel");
    refresh();
}

void ControllerKeyboardState::refresh()
{
    for (int i = 0; i < (int)_keys.size(); ++i)
    {
        std::string label;
        if (i < 40)
        {
            char c = (_symbols ? symbols : letters)[i];
            if (_upper && !_symbols) c = (char)std::toupper((unsigned char)c);
            label.assign(1, c);
        }
        else label = commands[i - 40];
        _keys[i]->setText(label);
        _keys[i]->setColor(i == _selected ? 48 : 32);
        _keys[i]->setTextColor(i == _selected ? 40 : 16);
    }
}

void ControllerKeyboardState::editKey(int key, unsigned character)
{
    SDL_Event event = {};
    event.type = SDL_KEYDOWN; event.key.keysym.sym = (SDLKey)key;
    event.key.keysym.unicode = (Uint16)character;
    Action action(&event, 1, 1, 0, 0);
    // The legacy KEYBOARD_OFF letter spinner must not replace the explicit keyboard.
    const auto mode = Options::keyboardMode;
    Options::keyboardMode = KEYBOARD_ON;
    _edit->keyboardPress(&action, this);
    Options::keyboardMode = mode;
}

void ControllerKeyboardState::press(int index)
{
    if (index < 40) editKey(SDLK_UNKNOWN, (unsigned char)_keys[index]->getText()[0]);
    else switch (index - 40)
    {
        case 0: _upper = !_upper; refresh(); break;
        case 1: _symbols = !_symbols; refresh(); break;
        case 2: editKey(SDLK_SPACE, ' '); break;
        case 3: editKey(SDLK_BACKSPACE); break;
        case 4: editKey(SDLK_DELETE); break;
        case 5: editKey(SDLK_LEFT); break;
        case 6: editKey(SDLK_RIGHT); break;
        case 7: editKey(SDLK_HOME); break;
        case 8: editKey(SDLK_END); break;
        case 9: done(); break;
    }
}

void ControllerKeyboardState::keyClick(Action *action)
{
    auto found = std::find(_keys.begin(), _keys.end(), action->getSender());
    if (found != _keys.end()) { _selected = (int)(found - _keys.begin()); refresh(); press(_selected); }
}

void ControllerKeyboardState::done()
{
    const std::string text = _edit->getText();
    if (!_target->acceptControllerText(text, false))
    {
        _hint->setText("Text is too long for this field, or contains an invalid character.");
        return;
    }
    // Pop first: a field's change callback can itself open or close another screen.
    _game->popState();
    _target->acceptControllerText(text, true);
}

void ControllerKeyboardState::cancel()
{
    _game->popState(); // The original field was never changed.
}

void ControllerKeyboardState::handle(Action *action)
{
    if (action->getDetails()->type == SDL_KEYDOWN)
    {
        const auto key = action->getDetails()->key.keysym.sym;
        if (key == SDLK_ESCAPE) { cancel(); return; }
        if (key == SDLK_RETURN || key == SDLK_KP_ENTER) { done(); return; }
    }
    State::handle(action);
}

void ControllerKeyboardState::controller(const FirstPerson::PadSample &now, const FirstPerson::PadSample &before, Uint32 ticks)
{
    using namespace FirstPerson;
    auto pressed = [&](int b) { return now.buttons[b] && !before.buttons[b]; };
    int direction = now.buttons[PadLeft] || now.axes[0] < -0.5 ? 0 :
        now.buttons[PadRight] || now.axes[0] > 0.5 ? 1 :
        now.buttons[PadUp] || now.axes[1] < -0.5 ? 2 :
        now.buttons[PadDown] || now.axes[1] > 0.5 ? 3 : -1;
    if (direction != _direction || (direction >= 0 && (Sint32)(ticks - _repeat) >= 0))
    {
        _repeat = ticks + (direction != _direction ? 350 : 110);
        _direction = direction;
        int row = _selected < 40 ? _selected / 10 : 4 + (_selected - 40) / 5;
        int col = _selected < 40 ? _selected % 10 : (_selected - 40) % 5;
        if (direction == 0 || direction == 1) col = (col + (direction == 0 ? -1 : 1) + (row < 4 ? 10 : 5)) % (row < 4 ? 10 : 5);
        else if (direction >= 2)
        {
            const int newRow = (row + (direction == 2 ? -1 : 1) + 6) % 6;
            if (row < 4 && newRow >= 4) col /= 2;
            else if (row >= 4 && newRow < 4) col *= 2;
            row = newRow;
        }
        _selected = row < 4 ? row * 10 + col : 40 + (row - 4) * 5 + col;
        refresh();
    }
    if (pressed(PadB)) cancel();
    else if (pressed(PadStart)) done();
    else if (pressed(PadX)) editKey(SDLK_BACKSPACE);
    else if (pressed(PadY)) { _upper = !_upper; refresh(); }
    else if (pressed(PadLB)) editKey(SDLK_LEFT);
    else if (pressed(PadRB)) editKey(SDLK_RIGHT);
    else if (pressed(PadA)) press(_selected);
}
}

#endif
