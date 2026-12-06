# Controllers

Native controller support is enabled by default when the OpenXcom3D mod is enabled. It uses SDL2's mapped gamepad interface, including in the desktop engine that renders through SDL 1.2 compatibility. Connect an Xbox or PS4 controller by USB or Bluetooth using your operating system. Availability depends on the controller model and the OS driver; a device must be recognized as an SDL game controller.

For a **Steam Controller**, add the game to Steam and select a **Gamepad** Steam Input layout. Configure its right trackpad as a right joystick for this layout. Steam supplies the mapped gamepad; the game does not require a Steamworks account or SDK. You can instead keep the existing Steam Deck keyboard/mouse layout: turn **Controller support** off to avoid two mappings acting on the same input. That layout uses Steam's keyboard; the native gamepad layout uses the built-in keyboard below.

## Default controls

Xbox names are followed by their PS4 equivalents. Position is the same on both controllers.

| Control | Menus, classic isometric and 3DIso | First person, with look captured |
|---|---|---|
| Left stick | Move pointer; point at screen edges to scroll a map | Walk and strafe, respecting movement mode and TU costs |
| Right stick | Up/down scrolls lists or sends the map's mouse-wheel action | Look around, with analog speed |
| A / Cross | Left click | Fire / confirm shot |
| RT / R2 | Left click | Fire / confirm shot; one shot or burst per press |
| LT / L2 | Right click | Cancel a target, open a nearby door, or zoom; hold to zoom |
| B / Circle | Escape / back | Kneel / stand |
| X / Square | Right click | Reload |
| Y / Triangle | Inventory when in battle | Inventory |
| LB/RB / L1/R1 | Previous/next soldier when in battle | Previous/next soldier |
| Back / Share | Switch isometric / first person when in battle | Switch to isometric |
| Start / Options | Escape / options | Escape / options |
| Right-stick click / R3 | Resume mouse look in first person's free cursor | Free the pointer to use HUD buttons |
| Left-stick click / L3 | — | Jump |
| D-pad up/down | View level above/below in battle; fine pointer movement in menus | Climb / descend |
| D-pad left/right | Rotate 3DIso like its HUD arrows; fine pointer movement in menus | Left/right hand action menu |

In a first-person popup the sticks control the pointer again. Use the pointer to reach the remaining HUD commands, including end turn, minimap, fire modes, 3DIso FREE camera and view reset. Most shortcuts follow your configured keyboard bindings; clearing a binding also disables its controller shortcut. Rotation and analog movement/look are direct camera inputs.

**Options → 3D VIEW** has a Controller support switch in Basic. Advanced → Controller also has a radial deadzone (18% by default), pointer speed, look speed and a separate invert-look option. Pointer speed scales with the game's UI, including Retina and Display-resolution 3DIso.

Release the controls after opening a menu, switching pointer mode, reconnecting, or returning focus to the game. Input resumes from neutral so a held trigger does not click a new dialog or fire after reconnecting. The first mapped controller is used; disconnect it to use another. Mouse and keyboard remain available.

## Mini keyboard

Selecting a text field with the controller opens a compact on-screen keyboard. It supports Latin letters, shift, digits, punctuation, spaces, backspace, delete and caret movement. Physical keyboard input can still enter the game's supported Unicode characters. Non-Latin controller layouts and IME composition are not included in this first version.

- Stick or D-pad selects a key; A / Cross types it.
- X / Square deletes the previous character; Y / Triangle changes case.
- LB/RB / L1/R1 moves the text caret.
- Start / Options or **Done** accepts the text as Enter would, including save-name and search callbacks.
- B / Circle cancels the draft without changing the original field.

The destination field keeps its numeric restrictions and maximum width. An invalid or oversized draft stays open for correction. Typing with a physical keyboard does not automatically open the mini keyboard.

**Steam Deck:** there the Deck's own keyboard (Steam's) opens instead, for any text field selected, with the pad, the trackpads or the touch screen, in its one-line mode (its Enter accepts and closes it), and closes when the field is done; the mini keyboard stays shut. Steam sets `SteamDeck=1` for the games it starts on the Deck, and SDL2 offers the keyboard then; on Wayland SDL2 offers the desktop's only when no physical keyboard is connected. Elsewhere the mini keyboard opens as above.

## Validation

The native macOS engine is tested with SDL2 virtual gamepads: click edges, analog movement, neutral gating, disabling input, unplugging, keyboard selection/accept/cancel, field width, numeric constraints and existing Unicode input. These checks exercise the production controller bridge and UI, not a separate input mapper. Real Xbox/PS4/Steam Controller hardware and wireless reconnect behaviour still need playtesting on each OS.

To repeat the native integration checks with your own TFTD data (disconnect physical controllers first):

```sh
python3 tools/ci/check_controller_macos.py \
  --profile /path/to/TFTD-profile \
  --save /path/to/tactical-save.sav \
  --output build/controller-smoke-new
```

The script uses `OpenXcom/build-m4-optimized` by default (`--build` can override it), creates a disposable profile and writes keyboard/battle captures. It does not modify the source profile or save. The output directory must not already exist.

The SDL interface is documented at [SDL GameController](https://wiki.libsdl.org/SDL2/CategoryGameController). Steam's supported gamepad and keyboard/mouse emulation is described in [Steam Input legacy bindings](https://partner.steamgames.com/doc/features/steam_controller/legacy_mode).
