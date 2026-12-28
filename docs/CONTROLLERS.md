# Oxce3D controllers

Native controller support is enabled by default when the OpenXcom3D mod is enabled. It uses SDL2's mapped gamepad interface, including in the desktop engine that renders through SDL 1.2 compatibility. Connect an Xbox or PS4 controller by USB or Bluetooth using your operating system. Availability depends on the controller model and the OS driver; a device must be recognized as an SDL game controller.

For a **Steam Controller**, add the game to Steam and select a **Gamepad** Steam Input layout. Configure its right trackpad as a right joystick for this layout. Steam supplies the mapped gamepad; the game does not require a Steamworks account or SDK. You can instead keep the existing Steam Deck keyboard/mouse layout: turn **Controller support** off to avoid two mappings acting on the same input. That layout uses Steam's keyboard; the native gamepad layout uses the built-in keyboard below.

## Steam Deck

Choose the **Steam Deck ZIP** for a native build tuned for the Zen 2 CPU in both LCD and OLED models. Extract into a fresh folder in Desktop Mode and add `play-deck.sh` to Steam. Leave Proton off. The standard Linux archive works on Deck too.

The launcher picks the display resolution on each launch. Geoscape and Battlescape start at 2× handheld or 3× on a Full HD display. Set them independently in **Options → Video**. Your saved scales persist across restarts and display changes.

**If 3DIso or first person slows down**, press **F7 twice** in battle. The Deck normally shows **GPU DIRECT**. If it shows **CPU**, lowering Render scale has no effect. Set **Options → 3D VIEW → Settings → Renderer** to **GPU**, confirm with **OK**, quit and reopen the same Deck shortcut. Check F7 again. **GPU READBACK** means the GPU is drawing but copies each frame back to the CPU.

**Updating the Deck ZIP?** Back up `user/`, run the new `play-deck.sh` once and update the Steam shortcut’s target and *Start In* folder. Follow the [profile transfer instructions](../OpenXcom3D_manual.md#1-installing). For a new profile, leave the old `steamdeck/options.cfg` behind so the launcher can apply Deck defaults. An AppImage update normally reuses your profile.

For a bug report, use **Options → Folders** to find the active **Config Folder**. The Deck ZIP and Linux archive use `user/steamdeck/options.cfg`. The AppImage normally uses `~/.config/openxcom3d/steamdeck/options.cfg`. For TWoTS, look in the `twots/` subfolder of that Deck profile. The desktop has its own settings.

Run `play-deck.sh` once from the unpacked folder to install the template. With the **AppImage (1.21 and later)**, add it to Steam and put `--steam-deck` first in **Properties → Launch Options**. For TWoTS, use `--steam-deck --twots`. Launch once, then choose **OpenXcom3D - Deck** under the shortcut’s **Controller settings → Templates** and apply it.

The launcher refreshes unmodified templates only. If a pad click does nothing or L5 releases the cursor, Steam may still be using an older layout. In **Edit Layout**, check that left pad click sends **A** and L5 sends **N**. Save a copy of your custom bindings before reapplying the template.

For automatic setup with the Linux archive, run `steamdeck/add_controller_layout.sh` in Desktop Mode after adding the shortcut. That script restarts Steam, backs up its layout selections and assigns the Deck template to Deck launches. Regular `play.sh` shortcuts keep the keyboard and mouse template.

In **Options → 3D View → Settings**, turn off **Deck button hints** to hide the banner and keep the wheel and performance profile. With hints on, each view shows its tip once per battle when you use the gamepad. Playing with a keyboard and mouse alone keeps the banner hidden.

Leave **Controller support** on and **Controller layout** on **Auto**. The Gamepad layout restores the standard controller bindings. For optional gyro with a virtual controller, set Steam Input to **Gyro as Mouse** while L2 is held. Use the in-game gyro option only for controllers exposing a gyro directly.

| Control | Map | First person |
|---|---|---|
| Menu ☰ (right) | Enter the selected soldier’s view | Return to the map |
| View ⧉ (left), tap | Game menu or Escape | Game menu or Escape |
| Left stick | Same as D-pad. Left/right turns one quarter, up/down changes one floor. Pan in FREE. | Walk and strafe |
| L3 | Toggle FREE in 3DIso | Return to 3DIso in FREE |
| Right stick | Move the cursor in iso and 3DIso. Push to an edge to scroll. Rotate and tilt in FREE. | Look |
| R3 | Reset 3DIso | Release cursor or resume mouse look |
| Right pad | Point and click. Move to a screen edge to scroll. | Look or use the released cursor |
| R2 / L2 | Select / right click | Fire / zoom |
| A / B | Select / back | Jump / kneel |
| X / Y | Kneel / inventory | Reload / inventory |
| L1 / R1 | Previous / next soldier | Previous / next soldier. With the wheel open, smaller / larger minimap |
| D-pad up / down | Change floor | Ascend / descend |
| D-pad left / right | Rotate 3DIso in steps | Select hand |
| L4 | Toggle tactical map | Tap for the full tactical map. Hold for the corner minimap |
| R4 | Flashlight | Flashlight |
| L5 | Toggle night vision | Toggle night vision |
| R5 | Open hit history | Open hit history |

**First-person minimap.** Hold L4 for 0.4 seconds to toggle the inset. Touch the left pad to open the command wheel, then press L1 or R1 to step through Off, Small, Medium and Large. Press B to close the wheel. The existing Deck layout already sends these inputs. Choose Top down or Isometric, orientation and trail under **3D View → Advanced → View and Camera**.

**Map movement.** Recenter the left stick between steps. For continuous panning press L3, move with the left stick, then press L3 again. New Deck profiles enable automatic edge scrolling. If you have an older profile, select **Options → Battlescape → Edge Scroll → Auto**.

**Reading the wheel in 1.20.** Highlight Aimed, Snap or Auto to see its TU cost and the balance after that action. A percentage appears only for a visible unit under the first-person crosshair with the game’s accuracy rules. It is an estimate. A disabled sector explains why. A packed item opens inventory and a held one opens its item menu. Nothing is equipped or primed by highlighting it.

**Mouse and keyboard.** On the map or in first person, press **Shift+Q** during your turn, then move toward a sector and click. Click the centre, right-click or press **Esc** to cancel. A plain **Q** still opens the left hand. No controller is required.

**Radial menu.** Touch the left pad to open the wheel. Slide toward a command, including diagonals. You can lift your finger, rest and try again. Click the pad on the command or press A to confirm the highlighted choice. To close the wheel without giving an order, slide to the center and click when **Cancel** appears, or press B. The right pad controls the pointer and first-person look. With a standard gamepad template, hold View and use the right stick and A. Release View to cancel. Snap, Aimed and Auto choose a firing mode. Grenade, Medic and Flare use the corresponding hand menu or open inventory for packed items. In first person Flare uses the existing light effect. Light and Akimbo toggle their respective modes. Dimmed choices are unavailable for the current soldier. The normal time unit and equipment rules still apply.

In menus, use the right pad or left stick to point, A to select and View to go back. Press A, B, Menu or a trigger to skip the intro. Release the controls after switching screens so a held input cannot trigger another action.

## Standard gamepad controls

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
