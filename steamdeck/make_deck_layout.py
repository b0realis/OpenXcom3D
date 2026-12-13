#!/usr/bin/env python3
"""Build a self-contained Steam Input layout for the native OXC3D Deck profile."""
from pathlib import Path

# Steam sends a gamepad for all ordinary buttons. The two pads and four
# rear grips supplement it. Each binding remains editable inside Steam.
def pad(name):
    return "xinput_button " + name


def key(name):
    return "key_press " + name


def group(source, mode, buttons, **settings):
    return source, mode, buttons, settings


groups = [
    group("button_diamond", "four_buttons", {"button_" + b.lower(): pad(b) for b in "ABXY"}),
    group("left_trackpad", "joystick_move", {"touch": key("SEMICOLON"), "click": pad("SELECT")},
          output_joystick=2, deadzone_inner_radius=3000),
    group("right_trackpad", "absolute_mouse", {"click": "mouse_button LEFT"}),
    group("joystick", "joystick_move", {"click": pad("JOYSTICK_LEFT")}, output_joystick=1),
    group("left_trigger", "trigger", {}, output_trigger=1),
    group("right_trigger", "trigger", {}, output_trigger=2),
    group("switch", "switches", {
        "button_escape": pad("START"), "button_menu": pad("SELECT"),
        "left_bumper": pad("SHOULDER_LEFT"), "right_bumper": pad("SHOULDER_RIGHT"),
        "button_back_left_upper": key("LEFT_BRACKET"),
        "button_back_right_upper": key("RIGHT_BRACKET"),
        "button_back_left": key("N"),
        "button_back_right": (key("O"), key("PERIOD")),
    }),
    group("right_joystick", "joystick_move", {"click": pad("JOYSTICK_RIGHT")}, output_joystick=2),
    group("dpad", "dpad", {"dpad_" + d: pad("DPAD_" + s) for d, s in
          zip(("north", "south", "west", "east"), ("UP", "DOWN", "LEFT", "RIGHT"))}, requires_click=0),
]


def encode(pairs, level=0):
    # KeyValues permits several groups with the same key.
    lines = []
    indent = "\t" * level
    for name, value in pairs:
        if isinstance(value, list):
            lines.extend([f'{indent}"{name}"', indent + "{", encode(value, level + 1), indent + "}"])
        else:
            lines.append(f'{indent}"{name}"\t\t"{value}"')
    return "\n".join(lines)


def layout():
    title = "OpenXcom3D - Deck"
    description = ("Menu changes view, R3 releases the cursor, L3 opens free camera. "
                   "Touch the left pad to choose a command and click it to confirm. "
                   "View opens options. Hold View for the stick wheel. Right pad is a mouse.")
    body = [("version", 3), ("title", "#Title"), ("description", "#Description"),
            ("controller_type", "controller_neptune"),
            ("localization", [("english", [("Title", title), ("Description", description)])])]
    sources = []
    for index, (source, mode, buttons, settings) in enumerate(groups):
        inputs = []
        for button, bindings in buttons.items():
            short, long = bindings if isinstance(bindings, tuple) else (bindings, None)
            press = [("Full_Press", [("bindings", [("binding", short)])])]
            if long:
                press.append(("Long_Press", [("bindings", [("binding", long)]),
                                             ("settings", [("long_press_time", 650)])]))
            inputs.append((button, [("activators", press)]))
        body.append(("group", [("id", index), ("mode", mode), ("inputs", inputs),
                               ("settings", list(settings.items()))]))
        sources.append((index, source + " active"))
    body.append(("preset", [("id", 0), ("name", "Default"), ("group_source_bindings", sources)]))
    return encode([("controller_mappings", body)]) + "\n"


if __name__ == "__main__":
    Path(__file__).with_name("controller_neptune_oxc3d_deck.vdf").write_text(layout(), encoding="utf-8")
