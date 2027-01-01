"""Writes the player's guide into pages/play.html on GitHub Pages (https://b0realis.github.io/OpenXcom3D/play.html), after
its hand-written steps to get the game running: every key, every setting with what it does and how it changes the play,
the 3D view's icons and messages, and every feature with its pictures. The words live here as data (KEYS, SETTINGS,
SCREEN, FEATURES), so a new key or setting is one entry. Only what lies between the page's guide markers is rewritten:
its styles (/* guide:css:begin */ ... /* guide:css:end */), its sections (<!-- guide:begin --> ... <!-- guide:end -->)
the manual from player_manual.py (<!-- manual:begin --> ... <!-- manual:end -->)
and its search (<!-- guide:script:begin --> ... <!-- guide:script:end -->); the steps around them are the page's own.
The page asks no other site for anything. Its pictures are in pages/img/guide/ (1280x800, from UFO and TFTD; XPiratez
only for its own features).
usage: python3 tools/make_guide.py   (updates pages/play.html)"""
import os
from html import escape

from manual_options import menu_sections, SHORTCUTS

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
IMG = 'img/guide/'
MANUAL = 'https://github.com/b0realis/OpenXcom3D/blob/main/OpenXcom3D_manual.md'

# ---------------------------------------------------------------------------------------------------------------------
# Keys: (group, [(keys, what it does, how it plays)]). The defaults; configurable commands can be rebound in Options > 3D VIEW > Controls
# (the 3D view's own and the game's night vision and frame counter keys; the game's others in its own Controls).
# ---------------------------------------------------------------------------------------------------------------------
KEYS = [
    ('Getting around', [
        ('<kbd>F8</kbd> or <kbd>V</kbd>', 'Switch between the isometric map and 3D (or the ISO/3D button). Back on the map it\'s centred on your soldier.',
         'Switch whenever you like, even mid-turn: the battle is the same one.'),
        ('<kbd>W</kbd> <kbd>A</kbd> <kbd>S</kbd> <kbd>D</kbd>', 'Walk and step sideways in real time. Each tile costs its normal time units; walking into a door opens it. On a lift or a ladder, or flying, W while looking up climbs and looking down goes down.',
         'Free movement can stand you anywhere in a tile, which matters for peeking and lean shots.'),
        ('<kbd>Numpad 8 2 4 6</kbd>', 'One tile ahead, back, left or right, almost at once, as a step on the map; two together make a diagonal. <kbd>7</kbd> <kbd>9</kbd> snap-turn 45&deg;.',
         'Tile-exact moves when you count time units.'),
        ('<kbd>Caps Lock</kbd>', 'Sprint on/off: every step is the game\'s run (Ctrl on the map), and an enemy coming into sight doesn\'t stop it, as with en passant (ENEMY SPOTTED still shows). Being shot at stops it: let go of the keys, and a new press walks on. SPRINT shows under the compass.',
         'Three quarters of a walk\'s time units, half as much energy again: cross open ground fast.'),
        ('<kbd>P</kbd>', 'En passant on/off: an enemy coming into sight no longer stops the walk (as Shift on the map). ENEMY SPOTTED still shows. Being shot at still stops it, as on the map: let go of the keys, and a new press walks on.',
         'Walk on past enemies at walking pace; sprinting does the same at a run.'),
        ('<kbd>Space</kbd>', 'Jump: a hop on the spot (1 TU); while walking forwards or sideways into something low (a fence, a crate, up to 15 voxels high) it vaults over, for 30 TU (a setting).',
         'A small bend of the rules (setting <i>Jump over low obstacles</i>).'),
        ('<kbd>,</kbd>', 'Emergency climb: where the step ahead is refused, up a ledge, over a fence (up to 20 voxels high; a tall wire fence too under the open sky) or out of a pit (or onto a low roof) onto the tile a level up. Costs half the unit\'s TU with nothing carried, up to all of them at a full load. The tile climbed onto must have a floor and be free.',
         'For the maps where a unit gets stuck with no way out (a sunken railway track, a ditch, a fenced yard). Bind it under Controls.'),
        ('<kbd>Page Up</kbd> <kbd>Page Down</kbd>', 'Fly up/down, ride a grav lift, climb a ladder. Off a lift, Page Up switches flight on, Page Down on the ground off. Purple arrows with LIFT PLATFORM show where a lift goes.',
         ''),
        ('<kbd>B</kbd>', 'Toggle suit flight or underwater swimming. The save remembers each soldier’s switch.', 'Use Page Down to land under power. Cutting flight in midair causes a drop.'),
        ('(set a key)', '<i>Turret only (tanks)</i>: TURRET on/off, as its button on the top bar: turning the view turns a tank\'s turret alone, at the turret\'s cost, the hull staying as it is. Kept in the save, tank by tank.', 'Swing the gun round without turning the whole tank: in the big mods a tank\'s turn costs far more than its turret\'s.'),
        ('<kbd>O</kbd>', 'Open the door you look at without walking through it, if it\'s in reach.', 'Look before you step into a room.'),
        ('(set a key)', 'Grab the item at your feet into a free hand, in 3D and on the map; with several items or no hand free, the inventory opens.', 'Give it a key on the 3D keys page: it has none.'),
        ('<i>Safe path</i> (set a key)', 'Held as you click a move on the map: the soldier takes stairs, ramps, lifts and ladders down where there are some, not a jump or a drop. A plain click moves the game\'s own way, <kbd>Ctrl</kbd> + click is its run.', 'Give it a key under Controls: it has none until you do.'),
    ]),
    ('Looking', [
        ('Mouse', 'Look around, all but straight up and down; the head turns 45&deg; for free, further turns the soldier at the game\'s cost (<i>Turning costs TU</i>; off, free).', ''),
        ('<kbd>&larr;</kbd> <kbd>&rarr;</kbd> <kbd>&uarr;</kbd> <kbd>&darr;</kbd>', 'Turn left / right, look up / down.', 'The 3D view\'s own keys: the map\'s scroll keys can go on W, A, S, D.'),
        ('<kbd>Home</kbd>', 'Look straight ahead, the way the soldier faces (the map\'s centre key).', ''),
        ('<i>no key at first</i>', 'Snap turn 45&deg; left / right (<i>Snap turn left</i> and <i>right</i> in the Controls).', ''),
        ('<kbd>1</kbd> &hellip; <kbd>0</kbd>', 'Turn to visible enemy 1 to 10 (or, with the free cursor, click its red button at the right).', 'Find every alien in sight in one key.'),
        ('<kbd>Left Shift</kbd> + <kbd>A</kbd> / <kbd>D</kbd>, held', 'Lean out left / right to peek round a corner. Off until the setting <i>Lean</i> is Peek or Tilt; <i>Lean left</i> and <i>Lean right</i> can also get keys of their own. The eye moves up to six voxels; a shot from a lean leaves from that side.',
         'You see the street round the corner; who is seen is still the game\'s call.'),
        ('The right button, held', 'Zoom: the view glides in four times closer, eight with <kbd>Space</kbd> held too. SCOPING shows how far.', 'Only the picture changes: aim and hit chance stay the same.'),
        ('<kbd>Alt</kbd>, held', 'Show which way visible units face. Hold when confirming a shot to keep the camera still for the whole burst.', 'Works in classic ISO and rotated 3DIso. See <a href="#projectile-camera">Projectile camera</a>.'),
        ('<i>Range (hold)</i>: a key of your choice', 'The rangefinder while held (setting <i>Rangefinder</i>; the digital one when that is Off).', 'No key until you give it one in Options, 3D VIEW.'),
        ('<kbd>N</kbd> or <kbd>Scroll Lock</kbd>', 'Night vision on/off (Scroll Lock: the game\'s own key for it).', ''),
        ('<kbd>F</kbd>', 'The flashlight on/off: a spot on the crosshair, day or night.', 'Only the 3D view is lit: aliens don\'t see you any better for it.'),
    ]),
    ('Fighting', [
        ('Left button', 'Fire at the crosshair in the current fire mode.', ''),
        ('<kbd>Wheel</kbd> / <kbd>J</kbd>', 'Previous / next fire mode: auto, snap, aimed, launch, melee, psi, use, throw, prime.', 'A gun starts on snap: aimed one notch down, auto one up.'),
        ('<kbd>Z</kbd> <kbd>X</kbd>', 'Snap / aimed shot. The auto shot has no key of its own by default: the wheel or <kbd>J</kbd> reaches it, or bind one.', 'In FPS style: snap = one round from the hip, aimed = one tight round, auto = a burst, hold the trigger for more.'),
        ('<kbd>G</kbd>', 'Switch hand: right, left, and the built-in weapon, each that gives something to use.', ''),
        ('<kbd>Y</kbd>', 'Toggle the selected Akimbo mode and its map marks. Y has no effect with Akimbo set to Off.', 'Switch to a single gun for aimed shots.'),
        ('<i>Akimbo style</i> (unbound)', 'Switch two guns between taking turns round by round and firing at once (volley).', ''),
        ('<kbd>Ctrl</kbd>+<kbd>Shift</kbd> + click', 'With a spray weapon\'s auto shot (X-Com Files\' miniguns): mark the spray burst\'s points, as on the map.', ''),
        ('Right button', 'Cancel the current action, or forget a target marked for <i>Confirm fire</i>; with nothing to cancel, open the closed door you point at if it\'s in reach, as on the map, or else hold to zoom (with a free cursor: hold and drag to look round).', ''),
        ('<kbd>T</kbd>', 'Throw a tactical flare: free, as often as you like.', 'Lights the 3D view only.'),
        ('<kbd>Insert</kbd>', 'The Doom cheats off, and the same ones back on.', ''),
    ]),
    ('The screen', [
        ('<kbd>C</kbd> or the middle button', 'Mouse look &harr; free cursor, to click buttons and hover soldiers for their cards. A middle click on a unit shows it, as on the map.', 'While the cursor is free, a blue hint shows the keys for mouse look and the map. Defaults are <kbd>C</kbd> and <kbd>F8</kbd>. On Deck, use R3 and Menu.'),
        ('<kbd>H</kbd>', 'The classic HUD on/off: every button of it works in 3D.', 'The map\'s whole bottom bar, if you prefer it.'),
        ('<kbd>Wheel</kbd> over a soldier\'s button', 'With the cursor free: steps the soldier\'s card, or the SOLDIER CAM, through the squad one soldier at a time (over &#9664; and &#9654; it scrolls the bar).', 'Look through every soldier\'s eyes in a few turns of the wheel.'),
        ('<kbd>]</kbd>', 'The 3D HUD hidden; again, the crosshair too (a clean view); again, all back. On the map: the map camera on/off.', ''),
        ('<kbd>Shift</kbd>+<kbd>Q</kbd>', 'Open the <a href="#wheel">command wheel</a> in 1.20.', 'Move to a sector and click. Click the centre, right-click or press Esc to cancel.'),
        ('<kbd>Ctrl</kbd>+<kbd>B</kbd>', 'Reopen the mission briefing on the map.', ''),
        ('<kbd>Ctrl</kbd>+<kbd>H</kbd>', 'Read the hit log.', 'Ctrl+Alt+H opens the turn diary.'),
        ('<kbd>F7</kbd>', 'Show FPS. In 1.20, cycle through compact FPS, performance details and off.', 'The upper-left line shows average frame time, MAX (the longest frame interval in the same sample), renderer, resolution and effective scale. GPU DIRECT keeps the finished frame on the GPU. GPU READBACK copies it through the CPU. Try Disabled under Display filter to avoid software scaling. Auto can change the scale during play. The line moves below an open minimap or camera window.'),
    ]),
    ('3DIso', [
        ('<kbd>F11</kbd> or the axis button', 'At the original angle and size, switch between 3D and original art for this battle. From a rotated, tilted, zoomed or free-camera view, reset the view first, keeping the chosen art.', 'The <i>3DIso art</i> setting chooses the starting art for new battles.'),
        ('The two curved-arrow buttons', 'Rotate 3DIso by a quarter turn.', 'Use the axis button to return to the original angle.'),
        ('<b>FREE</b>', 'Switch the 3DIso free camera on or off. Switching it off keeps its angle, tilt and zoom; right-click FREE to return to the original view.', ''),
        ('Right drag / middle drag', 'With FREE on: turn and tilt / move the camera.', 'These move the camera, not the soldier.'),
        ('<kbd>Ctrl</kbd> + wheel', 'With FREE off, Ctrl + wheel zooms at the pointer and the wheel alone changes floors. With FREE on, the wheel zooms and Ctrl + wheel changes floors.', ''),
        ('<kbd>Ctrl</kbd> + right-drag', 'Rotate 3DIso without FREE. Ctrl + middle-drag pans. A Ctrl + right click that doesn\'t drag is the map\'s.', ''),
        ('Other 3DIso keys: unbound', 'Bind map/3DIso, effects, zoom, quarter turns, tilt, reset and free camera under Controls. Shift with a bound turn key tilts instead.', 'F11 is the only 3DIso-specific keyboard shortcut assigned by default. See the <a href="#3diso">3DIso chapter</a>.'),
    ]),
    ('The game\'s own keys, in 3D too', [
        ('<kbd>K</kbd>', 'Kneel / stand: the view drops to kneeling height.', 'Kneeling steadies the aim, in either style.'),
        ('<kbd>I</kbd>', 'Inventory.', ''),
        ('<kbd>R</kbd>', 'Reload, from a clip anywhere on the soldier (the cheapest to reach). If nothing loads, a message says why.', 'The big mods charge the clip\'s move to the hand too.'),
        ('<kbd>Q</kbd> <kbd>E</kbd>', 'The left / right hand\'s action menu.', ''),
        ('<kbd>L</kbd>', 'The suit light: the game\'s personal light for the whole squad.', 'Unlike the flashlight it lights your tiles by the game\'s rules: aliens see you more easily at night.'),
        ('<kbd>Tab</kbd> <kbd>`</kbd>', 'Next soldier / the one before (or click &#9664; in the top bar); the 3D view looks through them.', ''),
        ('<kbd>M</kbd>', 'Open the full tactical map at your soldier.', ''),
        ('<kbd>Shift</kbd>+<kbd>M</kbd>', 'Toggle the <a href="#corner-map">first-person corner minimap</a>.', 'Release the cursor and roll the wheel over it to resize.'),
        ('<kbd>U</kbd>', 'Open the UFOPaedia in classic ISO, 3DIso or first person.', ''),
        ('<kbd>&#39;</kbd> (apostrophe), held', 'Show walking range in 3DIso.', 'Solid green preserves your reserve. Dashed amber spends it.'),
        ('<kbd>Backspace</kbd>', 'End turn.', ''),
        ('<kbd>F5</kbd> / <kbd>F9</kbd>', 'Quick save / load.', ''),
    ]),
]

# ---------------------------------------------------------------------------------------------------------------------
# Each entry has a label, default, choices, description and gameplay notes.
# manual_options.SHEETS supplies the menu order and the printed page breaks.
# ---------------------------------------------------------------------------------------------------------------------
SETTING_DETAILS = [
    ('Controller', [
        ('Controller support', 'YES', 'YES / NO', 'Native mapped Xbox and PS4 gamepads; Steam Controller through Steam Input gamepad mode. Works in menus, classic isometric, 3DIso and first person.', 'Keep support on with the OpenXcom3D - Deck template. For a custom layout that sends only keyboard and mouse events, turn it off if input is duplicated.'),
        ('Controller layout', 'Auto', 'Auto / Gamepad / Steam Deck', 'Auto selects the Deck controls when using the Deck launcher or Steam on Deck.', 'Choose Gamepad for standard controls.'),
        ('Controller deadzone (%)', '18', '5 to 40%', 'Ignores small stick movement around the centre; radial filtering keeps diagonal speed consistent.', 'Raise if a stick drifts.'),
        ('Controller pointer speed', '5', '1 to 20', 'Left-stick pointer speed in logical UI pixels, independent of Display resolution.', ''),
        ('Controller look speed', '5', '1 to 20', 'Right-stick turning speed in first person, reduced while zoomed.', ''),
        ('Gyro aim on L2', 'NO', 'YES / NO', 'Hold L2 or LT while looking in first person to aim with the motion sensor of a supported controller.', 'If Steam Input exposes a virtual pad without a gyro, map the gyro to mouse movement in Steam instead.'),
        ('Gyro sensitivity', '5', '1 to 20', 'Adjust how far your view turns with the controller. At 5 the two angles match.', 'Try a lower value for fine aiming.'),
        ('Invert controller look', 'NO', 'YES / NO', 'Reverse vertical right-stick look without changing mouse input.', ''),
    ]),
    ('Settings', [
        ('Gameplay', 'Extended+', 'FAITHFUL / Extended+ / TACTICUS / XMbl / FullQoL / FPS / Custom', 'FAITHFUL stays close to OXCE. Extended+ adds the map camera, names, exact aim and kill feed. TACTICUS and XMbl use Clear distance haze, Full shot info, a Small minimap and soldier readiness. XMbl also enables 3DIso, weather, voxel units, leaning, akimbo and obstacle flashes. It sets pixel size to 1, render scale to 50%, first-person light to Far light and 3DIso light to Cursor. FullQoL adds conveniences. FPS changes movement and aiming.',
         'Change one of its settings by hand and it becomes Custom; your mix is kept while you try the others.'),
        ('Graphics detail', 'Medium', 'Low / Medium / High / Custom', 'The renderer sets the available detail levels. CPU: Low has pixels twice as big and no sun shadows, Medium the HUD\'s resolution, High the battlescape\'s. GPU: Low the HUD\'s resolution, Medium the display\'s at 67% render scale, High at 100% with true colour, smooth colours, soft shadows, ambient occlusion and the lights\' effects.',
         'Low on a slow machine; with Renderer GPU, Medium on built-in graphics and High on a dedicated card.'),
        ('Deck button hints', 'YES', 'YES / NO', 'Show controls once per view per battle after gamepad input.', 'Turn this off to hide the banner and keep the wheel.'),
        ('Soldier readiness', 'NO', 'YES / NO', 'Show TU, reserves and done marks under squad numbers.', 'Check ammunition, wounds and fire at a glance.'),
        ('Recommended game options', 'Preview', 'Preview / Apply / Undo', 'In 1.20, compare current and proposed values before applying them. These include 640x400 for both maps, path costs, tooltips, auto-end and inventory stats. Mod-locked settings stay untouched.', 'Choose Undo to review the last changes, then Restore. Later manual edits are preserved. Save with OK in Options or discard with Cancel.'),
    ]),
    ('View and camera', [
        ('Soldier camera preview', 'YES', 'YES / NO', 'Hovering a soldier\'s button shows their card with a live helmet camera. A right click opens their SOLDIER CAM, big.',
         'See what each soldier sees without leaving the one you play.'),
        ('Minimap size', 'Off', 'Off / Small / Medium / Large', 'Size of the <a href="#corner-map">first-person corner map</a>.', 'Shift+M toggles it. M opens the full map.'),
        ('Minimap style', 'Isometric', 'Top down / Isometric', '<a href="#corner-map">Compare both styles</a>. A new 1.20 profile starts in Isometric. Upgrading keeps your choice.', 'Orange marks closed doors and cyan marks stairs and lifts.'),
        ('Minimap orientation', 'Fixed', 'Fixed / View up', 'Keep the map fixed or turn it with the soldier.', 'Top down calls the first choice North up. Fixed isometric puts north at the upper right.'),
        ('Minimap range', 'Auto', 'Auto / Close (15) / Medium (22) / Wide (30)', 'Set how many tiles fit across the window.', 'Auto increases the range with the window size. A fixed range keeps the same area in view.'),
        ('Minimap alerts', 'YES', 'YES / NO', 'Show <a href="#minimap-alerts">hit directions, near misses and visible grenades</a> on this floor.', 'Pink points up, dark red points down. Red means level or unknown.'),
        ('Minimap trail', 'YES', 'YES / NO', 'Show up to 18 recent steps on this floor.', 'Older steps fade.'),
        ('Map camera', 'Small', 'Off / Mini / Small / Medium / Large', 'The selected soldier’s camera follows your aim on the isometric map. Mini uses the squad card’s picture size and shrinks on narrow screens.',
         'Click for first person or right-click for a larger picture.'),
        ('Tactical map', 'In 3D', 'Off / In 3D / Both views', 'The map opened from the 3D view fills the screen: every unit a dot with a cone the way it looks (yours green with their numbers, the selected one blue, enemies red with their kind\'s first letters), short weapon names, the selected soldier\'s reach in blue, a live helmet camera; the wheel goes a level up or down, Ctrl and the wheel zoom; a click on a soldier selects them. Along the bottom the soldier\'s name, health, time units and weapon in the HUD\'s colours; the ? button shows the help. Both views: the game\'s map button and key open it from the isometric battlescape too. Off: the game\'s own map screen.', 'Both views for one map everywhere.'),
        ('Cameras see as the eyes', 'NO', 'YES / NO', 'YES: the helmet cameras see through smoke with the soldier\'s heat vision, as the 3D view. NO: a realistic camera.', ''),
        ('Camera artifacts', 'Light', 'Normal / Light / None', 'The helmet cameras\' bad signal: static, glitches, freezes. Light: lighter static, no glitch over 0.15 s. None: a clean feed. A fallen soldier\'s camera shows static at every setting.',
         'Light keeps the look of a live feed without its unreadable moments.'),
        ('Edge Scroll', 'Auto', 'Disabled / Trigger / Auto', 'On the first 3D View settings page. Auto scrolls at screen edges. Trigger requires holding the left mouse button at the edge.', 'Choose Disabled to pan with the keys and reach HUD buttons without moving the map. This also updates Battlescape.'),
        ('Mouse sensitivity', '5', '1 to 20', 'How fast the view turns with the mouse.', ''),
        ('Invert mouse', 'NO', 'YES / NO', 'Mouse forward looks down, as in a flight simulator.', ''),
        ('Field of view', '75', '50 to 110', 'How wide the 3D view is, in degrees.', 'Wider shows more around you; narrower makes far targets bigger.'),
        ('Start battles in 3D', 'NO', 'YES / NO', 'Begin every battle in the first-person view.', ''),
        ('Alien turn', '3D', 'Map / 3D / Facing', 'Map: the aliens\' turn on the isometric map. 3D: in 3D through your last soldier\'s eyes. Facing: so, the view held to your soldier\'s facing, at most 45 degrees to either side: you see what they can see.', ''),
        ('Aliens\' turn cameras', 'YES', 'YES / NO', 'In their turn the view cuts to where the action is: a soldier firing back, the nearest soldier who sees a moving alien, a soldier shot at by an alien nobody sees; helmet camera cards pop up for soldiers shot at, hit or mind controlled, and for a soldier going down out of view (DECEASED or UNCONSCIOUS).', ''),
        ('Head bob', 'YES', 'YES / NO', 'The view bobs with the soldier\'s steps.', 'Off if it makes you queasy.'),
    ]),
    ('Movement', [
        ('Sidesteps face the view', 'NO', 'YES / NO', 'With Turning costs TU. YES: before a sidestep the soldier turns to face where you look (the turn costs TU), front armour forward; a step back becomes a sidestep side-on, never the back.', 'YES to play defensively against reaction fire; NO for the cheapest steps.'),
        ('Turning costs TU', 'YES', 'YES / NO', 'YES: the head turns 45&deg; for free, beyond that the soldier turns at the game\'s cost, as on the map. NO: the soldier turns with the view for free.',
         'YES is the classic rule: facing costs time units and decides reaction fire. NO is relaxed play.'),
        ('Movement', 'Tiles', 'Free / Tiles', 'Free: walk anywhere, stepping into the next tile when you cross into it (aslant, a diagonal step, as on the map). Tiles: a press walks one tile.',
         'Tiles feels like the map; Free lets you stand to one side of a tile (lean shots, peeking).'),
        ('Walking speed', '4', '1 to 8 tiles a second', 'How fast the soldier walks in first person. Every tile still costs its time units.', "For click-to-move walking and shot animations in 3DIso, use the game's Battlescape speed options."),
        ('Flight cost per level', 'Rules', 'Rules / 0 to 24', 'What a flying (or swimming) soldier pays to rise or sink a level in 3D. Rules: each its armor\'s own cost, as the game has it. A number: that for every flyer (0: free).', 'Rules keeps the game\'s slower flyers slow; the original game charges about 8.'),
        ('Jump over low obstacles', 'NO', 'YES / NO', 'Jump while walking forwards or sideways into something low (up to 15 voxels high) vaults over it, for 30 TU.', 'Bends the rules a little: on the map a fence makes you walk round.'),
        ('Fall damage', 'NO', 'YES / NO', 'Stepping off a ledge or cutting flight in midair causes a drop. With damage on, press again within six seconds to confirm. Four levels or more are lethal.', 'Use Page Down to land under power. Unsafe landings still prompt with damage off.'),
    ]),
    ('Aiming and combat', [
        ('FPS-style shooting (easier)', 'NO', 'YES / NO', 'NO: the game\'s own accuracy, its hit chance by the crosshair. YES: FPS-style shooting, far easier: rounds along the crosshair with a spread, recoil, from your eye.',
         'The big choice: see <a href="#styles">Two ways to play</a>.'),
        ('Recoil', 'YES', 'YES / NO', 'Each shot kicks the view up (and climbs it in a burst with FPS-style shooting). NO: the view stays still; the gun in hand still kicks.', ''),
        ('Akimbo', 'Off', 'Off / 1H / Full / 1H volley / Full volley', '1H pairs one-handed guns. Full allows any compatible pair. Guns alternate rounds. Volley fires straight shots together. Arcing shots still fire in sequence. Accuracy drops by 20% per gun. The pair costs 10% more than the dearer shot.', 'Press Y to switch back to one gun for an aimed shot. Arcing guns always fire in sequence.'),
        ('Lean shots', 'NO', 'YES / NO', 'Standing to one side of the tile shoots from that side: the game\'s own off-centre origins.', 'Peek and shoot round a corner (with the game\'s own targeting; FPS style always shoots from the eye).'),
        ('Throwing', 'Classic', 'Classic / Modern', 'Throws and arcing shots from the 3D view. Classic: at the middle of the tile under the crosshair, as on the map. Modern: at the exact point under the crosshair, from a start that slides round the unit, so the curve moves smoothly as you aim.', ''),
        ('Lean', 'Off', 'Off / Peek / Tilt', 'Left Shift with A or D leans out to peek; Tilt tilts the view too.', 'Shows round corners; a shot from a lean leaves from that side.'),
        ('Melee hits walls and downed', 'NO', 'YES / NO', 'A blow at the wall, door or object under the crosshair strikes it; a blow can hit a body lying beside you, diagonally too; the floor or ceiling you aim at takes the blow too.', 'Break through a wall with a hammer, as the map\'s terrain melee does in some mods, or the floor at your feet.'),
        ('Aim at exact point', 'YES', 'YES / NO', 'Shots go for the exact point under the crosshair (on the open sky, the air on its line). NO: for its tile, as in the original.',
         'The game\'s accuracy applies either way.'),
        ('Close range: from the eye', 'NO', 'YES / NO', 'Game\'s own targeting: a straight shot at something within 2 tiles leaves from your eye, so it goes where the crosshair is.', 'Up close the game\'s muzzle point often can\'t reach what you see (the laser then says OFF).'),
        ('Show trajectory', 'All', 'Arcs / All / Off', 'Arcs shows throws and arcing shots. All adds a red laser for straight shots when Weapon in hand is on.', 'No surprise "No line of fire": a refused shot\'s laser shows dimmed.'),
        ('Confirm fire', 'NO', 'YES / NO', 'The first click marks the target and shows its path; a second click fires.', 'Never waste a shot on a slip of the mouse.'),
        ("Flash what's in the way", 'NO', 'YES / NO', 'If the game refuses a shot or throw, the obstruction flashes in first person.', 'XMbl enables this. The map and 3DIso already highlight obstructions.'),
        ('Force blocked shots', 'NO', 'YES / NO', 'A straight shot with no line of fire fires anyway along the line to the crosshair, as with Ctrl held.', 'A round may clear thin cover, or hit it.'),
        ('Instant chain explosions', 'NO', 'YES / NO', 'In 3D, a chain of explosives goes up as one big blast: the blast that sets it off plays, with one big boom, and fireballs ripple out to each explosive a moment apart.',
         'Long chains of barrels and fuel without the wait; the wreckage is the same. An explosion that sets nothing off plays as ever.'),
        ('Realistic hitboxes', 'NO', 'YES / NO', 'Units are hit, and seen, exactly where their pictures show, for everyone, in 3D and on the map. A unit\'s picture stands where the 3D view draws it, its feet on the floor\'s top, as wide as it is drawn (a bat\'s wings, a Cyberdisc\'s rim count over the next tiles too), and a shot meets the very pixel it passes through: solid, a hit; see-through, it flies on. Your own shots in 3D meet the picture exactly as you see it, leaning as it leans when you look up or down, smooth up close with Sprite upscaling.',
         'What you see is what you hit: a shot between the legs passes, one at a gun held out hits, and a kneeling soldier is as small as he looks: a shot just over his head goes over. Only the art a unit\'s picture lays flat on the floor in front of its feet is never hit. Arcs too: a bow\'s arrow hits the picture it comes down on, a big unit aimed at its middle. NO: the game\'s own hit shapes.'),
        ('Quick deaths', 'NO', 'YES / NO', 'Units killed or knocked out are down at once: bursts fire on, falls play on their own and together, in 3D and on the map; your soldier falls on their camera card while the view goes on to the next.', 'Doom-style pace: chaingun through a group without waiting for each fall.'),
        ('Live motion scanner', 'NO', 'YES / NO', 'Keep scanning as you move and through the enemy turn, or take a single reading. Click the round display to dismiss it for free. In FPS, release the cursor first with C or the middle mouse button.', 'FullQoL and FPS enable live scanning.'),
        ('Obliteration', 'Off', 'Off / On / Override', 'Off: only a mod\'s own overkill (its heavy weapons) leaves no corpse. On: in UFO, TFTD and mods without overkill of their own, explosives, lasers, plasma (Gauss, Sonic) from 50 damage and armour-piercing heavy rounds have overkill too, as in XPiratez and The X-Com Files: a unit they take far below its health leaves no corpse, and a blast destroys its gear. The 50 damage minimum only applies to the extra overkill rules. When a mod removes a body through its own overkill rule, the full effect plays even below 50 damage. Override: the same in mods with overkill of their own, for their weapons without it. A unit killed beyond its overkill bursts into the pieces of its body, away from the hit, charring as they fly; flesh bursts into blood in its own colour (a Sectoid green), machines spark. A blast that destroys a body on the floor bursts it too.', 'On and Override change the rules: corpses and gear lost to plasma, explosives and rail guns. A mod\'s own overkill stays as it is. The bursts need Particles; in 3DIso also 3DIso 3D effects.'),
        ('Auto-equip guns first', 'YES', 'YES / NO', 'Soldiers with no saved loadout take guns before melee weapons, the hardest-hitting first, launchers last. NO: OpenXcom\'s own auto-equip.', 'OXCE has no ranking: its order changes between builds, so in XPiratez or X-Com Files it often hands out staffs and swords first.'),
    ]),
    ('Graphics and light', [
        ('Smooth lighting', 'YES', 'YES / NO', 'The battle\'s light blends smoothly from tile to tile. NO: tile by tile, as the map shades it.', ''),
        ('Distance haze', 'Normal', 'Normal / Light / Clear', 'How soon far terrain fades into the haze, and how thick Unseen terrain\'s Fog is (Clear: none).', ''),
        ('Unseen terrain', 'Mist', 'Mist / Fog / Visible', 'Terrain your squad hasn\'t seen. Mist: slate shapes, misty further off. Fog: 0.9\'s dark shapes in a fog rising from the edge of sight to the view\'s end, as thick as the haze. Visible: drawn as it is, a little greyer.',
         'Units and items stay hidden until seen. Visible is the slowest; with a long View distance it shows a whole map.'),
        ('View distance', '60', '60 / 80 / 100 / 130 / 160 / 200', 'How far the 3D view reaches, in tiles; the haze closes in over the last stretch, so the end keeps a slight mist.',
         'Further costs a little more. With Unseen terrain Visible and Light haze: whole-map screenshots.'),
        ('Fog of war in 3D', 'Off', 'Off / As map', 'Off: terrain the view sees within your soldiers\' sight range shows as seen, explored or not (no dark floor below the stairs). As map: only explored terrain.',
         'The 3D view only: the map and its exploring stay the game\'s; units stay hidden until seen.'),
        ('Smoke', 'Modern', 'Modern / Original', 'Modern: the game\'s smoke as soft see-through clouds. Original: the games\' own smoke animation, as the map draws it.',
         'Either way units the game hides stay hidden.'),
        ('Smoke opacity', '80%', '0% to 100%', 'The most smoke hides, smoke over smoke too, for both looks. 0%: no smoke drawn. 5%: barely there. 100%: opaque.',
         'Lower it if smoke hides too much of the street; your soldier sees what the game says either way.'),
        ('Night smoke opacity', '45%', '0% to 100%', 'The same in the dark: on a night mission (lamp-lit or suit-lit smoke too), and by day on dark maps and in unlit rooms.',
         'Lower if smoke at night is blinding.'),
        ('Laser glow', 'YES', 'YES / NO', 'The FPS sight has a bright core and a soft red glow. Turn this off for the thin line.', 'Use Weapon in hand and Show trajectory → All. Blocked shots stay dim.'),
        ('Weapon in hand', 'YES', 'YES / NO', 'The weapon at the bottom of the view is built from its inventory picture.', 'Turning this off hides the weapon and its FPS aiming laser together.'),
        ('Sprite upscaling', 'Finest', 'Finest / Off', 'Units, items and effects up close scaled the way pixel art scales well (xBRZ, six times bigger), each pixel a shade of the colours the art has there, the shading softened inside each colour, eyes and highlights kept. Off: the pixels as drawn. (The Meta Quest also has Smooth+ and Smooth, four times bigger.)', 'Finest\'s frames take more memory (about 60 MB at most).'),
        ('Unit size', '100%', '80% to 100%', 'Soldiers, aliens, corpses and items drawn a little smaller, so tall sprites fit under low ceilings.', 'Only the picture: what shots hit stays the game\'s (see <i>Hitboxes</i>).'),
        ('Muzzle flashes', 'YES', 'YES / NO', 'Gunfire, hits and blasts flash, and a unit hit, standing or down, flashes for a moment. NO: no flashes (a unit hit only flinches), steady UFO lights, no camera glitches.', 'Off if flashing light bothers you.'),
        ('Flashlight', 'Beam', 'Beam / Far light', 'Beam: a spot from your weapon that fades with range. Far light: a light where you aim, a pool six tiles across, as bright at any range.', ''),
        ('Screen shake', 'YES', 'YES / NO', 'Explosions, hits, falls and your own shots shake the view. NO: nothing shakes it.', ''),
        ('Gore', 'All', 'Off / Basic / +Water / +Lens / All', 'Basic shows blood stains, heavy-hit spray and charred bodies. +Water adds drifting blood clouds underwater and a brief cloud when blood lands on water. +Lens adds brief splashes on the visor from nearby bursts. All adds both.', 'For underwater effects with a clear visor, choose +Water. Spray and haze require particles. Blood trails remain separate.'),
        ('Blood trails', 'NO', 'YES / NO', 'Units with fatal wounds leave blood on the floor in their own blood\'s colour (a Sectoid green; aliens bleed with the game\'s Alien bleeding, which Recommended game options switch on; machines, tanks and a Cyberdisc, leave none): drops on every tile they walk, more with more wounds, and a pool that grows each turn where they stay or lie. A medikit that patches every wound stops it. Every bleeder\'s, seen or not: follow a wounded alien\'s trail, on the floors your squad has found. A big unit bleeds on each of its tiles. Kept the whole battle and in the save.', 'Visible in first person and, with 3DIso 3D effects on, in 3DIso. The classic map does not show the trails.'),
        ('Futuristic night vision', 'YES', 'YES / NO', 'YES: under night vision units, bodies and items keep their colours, as on the map; the world goes green. NO: realistic, all green.', ''),
        ('Particles', 'All', 'All / Effects / Off', 'Effects: sparks, debris, smoke, fire, trails. All: also dust, fireflies, bubbles and weather. Every lift shows a beam of light rising through it, in its pad\'s colours.', ''),
        ('UFO lights and aura', 'NO', 'YES / NO', 'UFOs glow: steady hulls with pulsing lights, their own coloured light, evenly inside them, and an aura of motes outside; only once a UFO has been seen.', 'Inside a UFO the view stays sharp: its light only colours it.'),
        ('Parts without shape', 'All', 'Lifts / All / Off', 'Parts the map draws with no shape in the game\'s data, shown as see-through ghosts (a pool\'s water solid): ladders, lift pads, the shops\' racks, liquid over a floor, the rest of fences and catwalk gratings the game gives only a few voxels; low parts such as crops and rubble stand solid, as on the map, and a wheat field as a solid block.',
         'Ghosts are only pictures: shots, sight and walking go through them as the game says.'),
        ('Open doors as ghosts', 'YES', 'YES / NO', 'What is left of a sliding door once it is open (a UFO\'s door, a mod\'s electric door) is seen through and never in the way, as the parts without shape. NO: solid, as the picture draws it.', 'Leave on; NO if you prefer the door\'s rim solid.'),
        ('Water warble', 'YES', 'YES / NO', 'Give the underwater view a gentle ripple.', 'Turn this off for a steadier picture. Ambient bubbles use the Particles setting.'),
        ('See-through', 'All', 'Off / Crops / All', 'Crops: crops, flower beds and rubble without a real 3D shape, drawn solid as on the map, shown a bit see-through instead, so units in a field show. All: also a corpse or item under the crosshair turns faint while you aim past it.', 'All sees past the big mods\' tall corpses to what your shot reaches.'),
        ('Discreet map edge', 'NO', 'YES / NO', 'Small red dots along the map\'s edge instead of the yellow tape.', ''),
    ]),
    ('HUD', [
        ('Crosshair', 'YES', 'YES / NO', 'The crosshair; its shape tells the fire mode.', ''),
        ('Shot info', 'Costs', 'Off / Basic / Costs / Damage / Full', 'Basic: the fire mode, hit chance and time units right of the crosshair (a melee blow\'s hit chance as the map\'s action menu gives it). Costs: the action\'s other costs under it too (energy, health, stun, morale, mana). Damage: the shot\'s damage range under the hit chance instead, as the map shows it with Alt (your soldier\'s stats and the distance counted, in the damage type\'s colour). Full: both.', 'Yellow: you can; red: you can\'t. The big mods\' weapons often cost energy.'),
        ('Rangefinder', 'Off', 'Off / Digital / Analogue', 'The range in tiles. Digital: left of the crosshair, how many tiles away the point under it is. Analogue: a scope\'s scale; stand a unit on its line and read the tiles where its head meets the curve. It grows with the zoom.', 'The game counts a shot\'s range and its accuracy dropoff in these tiles.'),
        ('Accuracy line', 'NO', 'YES / NO', 'A green line under the crosshair: with the game\'s own targeting, bright where a hit lands and dotted out to where a miss can stray; in FPS style, the spread.',
         'The lower the hit chance, the more rounds miss and spray out to the dotted ends.'),
        ('Blast radius', 'Ring', 'Off / Ring / Bubble', 'In first person and 3DIso, Ring traces the predicted blast on the floor. Bubble adds a low dome with bright lines where it meets walls, objects and units. <a href="#blast-preview">Compare the previews</a>.', ''),
        ('Unit names', 'YES', 'YES / NO', 'The name of the unit you point at, under the crosshair.', ''),
        ('Stat bars', 'Scaled', 'Scaled / Percent / Game\'s own', 'Scaled uses one pixel per point. If a stat’s maximum exceeds 100 or the available width, only that bar switches to a percentage.',
         'At 150 of 200 health, the bar is three-quarters full.'),
        ('Hitboxes', 'Always', 'Off / Aimed at / Blink / Always', 'Outlines where shots can hit units: the unit you aim at, or every unit in sight (blinking or always). Without Realistic hitboxes, the game\'s own hit shapes (often smaller than the pictures); with it, a line round what the lines of fire really test, worked out the same way they are, so the outline is the hit shape itself.',
         'Works in 3DIso at every rotation and in both art styles, independently of 3DIso 3D effects. Aimed at follows the visible unit under the pointer. With Realistic hitboxes a voxel body\'s outline follows the body, as in 3D; a picture\'s is the game\'s box (the camera\'s picture is not the one a shot meets). Nearer cover can hide it.'),
        ('Glowing outlines', 'NO', 'YES / NO', 'The hitboxes and a throw\'s path glow.', ''),
        ('HUD icon style', 'Respective', 'Respective / OXCE / 3D', 'Artwork for the selected arrow and downed units. Respective uses OXCE art in iso views and 3D art in first person.', 'XMbl selects 3D. Missing OXCE downed artwork uses the 3D marker.'),
        ('Downed unit icons', 'Always', 'Crosshair / Always / Off', 'Icons for an unconscious unit: burning, bleeding, shock, out cold.', 'Know whom to carry out first.'),
        ('Enemy markers', 'Clear shot', 'Clear shot / All red / As map', 'The arrows over the enemies, coloured as their buttons: red if this soldier sees it, green if only the squad does. Clear shot: yellow if his line to a green one is clear (smoke, the dark, camouflage or the distance hide it from him).',
         'Yellow: a shot can get there, though the selected soldier cannot see it. With 3DIso 3D effects, the markers keep their relative screen size at Battlescape and Display resolution.'),
        ('Wounded markers', 'On', 'On / Off', 'Arrows over your own the game flags at the right, in their buttons\' colours and numbers: blue wounded, purple about to pass out; a body\'s over where it lies, none over the soldier you look through.',
         'See at a glance who needs the medi-kit, and where.'),
        ('Damage numbers', 'Off', 'Off / On / Overkill', 'A hit\'s damage rises over the unit and fades: the health lost after the armour in red, the armour it wore off in blue, the stun in purple, what an energy shield lost in white (X-Com Files, XPiratez), a grey 0 when the armour stopped it all. In 3D over the unit\'s head (behind walls hidden) and on the map, for every hit on a unit your squad sees, whoever struck. Overkill: a killing hit also shows, in orange after the red, the health it took past what the unit had (1 +52).', "Also shown above visible units in 3DIso, at every rotation and in both art styles. The numbers report the game's actual damage, including what a burst or blast did."),
        ('Friendly fire warning', 'YES', 'YES / NO', 'Blue <a href="#friendlies">Friendly fire?</a> warns of teammates in the shot path or blast. A yellow explosion triangle takes priority when the shooter is in the estimated blast on the impact floor.', 'Independent of the laser and ring. It never blocks an action. Scatter, cover and secondary explosions may change the result.'),
        ('Kill feed', 'YES', 'YES / NO', 'Enabled from Extended+ upwards. The latest five events appear at top right for eight seconds each. Open a soldier card and the feed moves below it. A known weapon appears before the gold Zs on a knockout. Squad names are blue and enemies red. An unseen attacker stays unknown. Fire, bleeding, smoke, acid and explosions have their own symbols.', 'On the map, in first person and in 3DIso. Contributed by <b>tapahob</b> in <a href="https://github.com/b0realis/OpenXcom3D/pull/314">#314</a>.'),
        ('Detailed hit log', 'NO', 'YES / NO', 'The game\'s hit log (Ctrl+H, and the turn\'s diary, Ctrl+Alt+H) is the original in 3D as on the map. YES: after each hit\'s word (0, hit, HIT) it also names whom the hit hurt, the health and stun it took, and whether it caused a knockout, kill or obliteration. For example, HIT (Sectoid Soldier 30, stun 2, killed). A unit your squad doesn\'t see stays unseen. On the map too.', ''),
        ('Incoming fire indicator', 'YES', 'YES / NO', 'In first person, a red crescent means you lost HP. An amber crescent means a hit cost no HP. Top is ahead, bottom is behind. A small chevron marks a visible shooter above or below you.', 'The crescents turn with you and fade over 1.5 seconds. A burst refreshes one direction. Crossfire can show several at once. Hidden shooters give a rough direction only.'),
        ('Near-miss indicator', 'NO', 'YES / NO', 'A passing shot leaves a faint amber arc in first person for 0.6 seconds.', 'Works independently of the hit indicator and minimap.'),
        ('Compass', 'YES', 'YES / NO', 'A compass at the top right: your heading, the way the soldier faces, and (with turning at a cost) how far the head turns for free.', ''),
        ('Compass: step costs', 'NO', 'YES / NO', 'YES: round the compass, the time units a step each way costs right now (the top is forward), a level up or down by the climb arrows, and what a turn costs under it. Light blue for a sidestep, yellow or red on costly ground, grey when the soldier can\'t pay.', ''),
    ]),
    ('Sound', [
        ('Dynamic music', 'NO', 'YES / NO', 'Tenser music while aliens are in sight.', ''),
        ('Hit, kill and swing sounds', 'NO', 'YES / NO', 'A tick for a hit, a duller one for a hit that did no harm, a double tick for a kill, a swoosh for your swings, your heartbeat once hurt below half health, and window glass shattering.', "The optional hit/kill confirmation sounds work in first person and 3DIso. The game's own sounds, including alien death cries and weapon sounds, play with this on or off."),
        ('Ambient sounds', 'On', 'On / Quiet / Off', 'Rain and wind in the weather that has them, muffled under a roof, and the fires near you crackling from their side, louder as you come closer. Made by the game; Quiet: half as loud.', 'Hear the storm outside, and a fire before you see it.'),
        ('Burst sound freeze', 'YES', 'YES / NO', 'When the soldier you look through bursts (Obliteration), the blow\'s sound hangs like a frozen computer\'s: its first tenth of a second stutters until about 0.7 s, then silence; rain, wind and fires hush with it. First person only.', 'Their camera dies with them, sound and all. NO: the sound plays in full.'),
    ]),
    ('Screen', [
        ('FPS counter', 'NO', 'YES / NO', 'Show the frame rate during play. F7 cycles through the available displays.', 'The extended line gives frame time, renderer, resolution and effective scale. See <a href="#trouble">performance checks</a>.'),
        ('Renderer', 'CPU', 'CPU / GPU', 'GPU: the graphics card casts the 3D world\'s rays, the same picture as the CPU\'s. Proved on Linux and on an Apple silicon Mac, new on Windows; the CPU draws by itself wherever the card can\'t.',
         'Display resolution is more demanding. GPU can improve frame rate; performance depends on the machine, resolution, scene and enabled effects.'),
        ('3D resolution', 'HUD', 'HUD / Battle / 2x / 3x / 4x / Display', 'How fine the 3D world is drawn: as its HUD (magnified with it), as the battlescape, 2 to 4 times the battlescape (magnified into the display), or as the display itself whatever the Battlescape scale. Display is heavy on the CPU; made for Renderer GPU; 2x is lighter. The game\'s Display Filter (xBRZ, HQx, the CRT shaders) changes the 3D world only where it is drawn into the game\'s own screen: at HUD, not from 2x to Display.', 'This controls first person. The tactical 3D map has its own 3DIso resolution setting. Display gives finer detail; lowering the resolution reduces rendering work.'),
        ('HUD scale', 'Auto', 'Auto / x1 / x2 / x3 / x4', 'How many times the 3D HUD is magnified on a big screen. Auto: as big as fits (x3 at 1920×1080). With 3D resolution at Display it counts the display\'s own pixels, whatever the Battlescape scale.', 'x2 on a big screen: a smaller HUD, more room.'),
        ('Render scale', '100%', 'Auto / 50% / 60% / 67% / 75% / 85% / 100%', 'Renderer GPU only. The 3D world drawn with fewer rays and magnified on the card; units, effects and the HUD stay sharp. 50% is a quarter of the rays. Auto picks the scale that holds the frame rate.', 'Auto on a Steam Deck or integrated graphics; 100% on a good card.'),
        ('Pixel size', '1', 'Auto / 1 / 2 / 3', 'Each ray colours a block of pixels: chunkier, much faster on big screens.', 'Auto: full detail up to 640&times;400, blocks of 2 above (with Renderer GPU always full detail). The small cameras always have full detail. A click goes round them.'),
        ('Shadows', 'On', 'Off / On / Soft / Lamps / Soft+lamps', 'Ray-traced shadows from the sun, lamps, your flashlight and flares, and under every unit; a flare, and by day the sun, throws a unit\'s soft shadow along the ground. With Renderer GPU also Soft: the sun\'s shadows get a soft edge, wider the further they fall; Lamps: the three strongest lamps and every flare in reach throw shadows, not only the strongest; Soft+lamps: both.', 'Off on slow machines; Soft is cheap on the card, Lamps for night missions in towns.'),
        ('Supersampling', 'Off', 'Off / x2 / x4', 'Renderer GPU only. Two or four rays a pixel, blended: edges, far fences and fine texture stop shimmering as you turn. Costs as many times the rays.', 'x2 costs little on a good card; x4 for the cleanest picture.'),
        ('Ambient occlusion', 'NO', 'YES / NO', 'Renderer GPU only. Corners, the foot of walls and the gaps between things are darker: the blocky world gets depth.', 'YES: cheap, and rooms look solid.'),
        ('True colour', 'NO', 'YES / NO', 'With Renderer GPU and the view drawn past the game\'s screen: 3D resolution 2x to Display for first person, or any 3DIso resolution but Battlescape for the tactical view. The 3D world in full colour, past the palette\'s 256; units, effects and the HUD stay the palette\'s.', 'Combine with Smooth colours and Supersampling for smoother shading and edges.'),
        ('Smooth colours', 'NO', 'YES / NO', 'With True colour. Light, shadows, haze, the sky and animated parts blend smoothly where the palette\'s picture has a dot pattern.', 'YES: no dots swimming over walls at high resolutions.'),
        ('Coloured lights', 'NO', 'YES / NO', 'With True colour. Shots in flight, explosions, fires and muzzle flashes light the walls and ground round them in their own colour.', 'YES: firefights at night look the part.'),
        ('Reflections', 'NO', 'YES / NO', 'With True colour. The sea and still water mirror the sky, the clouds and what stands by them; window glass what is in front of it; a UFO\'s metal (with Metallic surfaces) what is round it. Units show in the mirrors too, and so do you. Off: no mirror anywhere.', 'YES for TFTD\'s surface missions.'),
        ('Liquid screens', 'YES', 'YES / NO', 'With Reflections: the alien entertainment panels\' screens ripple like water standing on end and mirror the room around them.', 'A mod names its panels in its rules (liquidScreens:).'),
        ('Light shafts', 'NO', 'YES / NO', 'With True colour. The flashlight, flares, lamps and coloured lights show as beams and glows in smoke, and everywhere under the sea.', 'YES for night missions and TFTD.'),
        ('Surface relief', 'Off', 'Off / Subtle / Strong', 'Renderer GPU only. Walls, floors and objects show a little relief, read from their own drawings: lights bring out bricks, panels, bales and paving. A UFO stays smooth polished metal. Switching it takes some time: the card makes its programs again.', 'Subtle everywhere; Strong for night missions, where lamps and the flashlight bring it out.'),
        ('Metallic surfaces', 'Off', 'Off / On', 'On the GPU, sunlight and your flashlight give UFO hulls a smooth sheen.', 'Reflections controls the separate mirror effect.'),
    ]),
    ('Cheats', [
        ('Live command feed (debug)', 'NO', 'YES / NO', 'Replace the isometric screen with the <a href="#command-feed">live command feed</a>.', 'Select ISO on the drone, then 3D for 75%, 50% or classic. Maximise 3DIso for FREE.'),
        ('Sharp command feed', 'YES', 'YES / NO', 'Draw the 3DIso drone at display resolution where supported.', 'Switch off to reduce rendering work while keeping your zoom.'),
        ('Command feed mini HUD', 'YES', 'YES / NO', 'Show the active hand, item, ammunition, action and TU cost.', 'Toggle with HUD in the soldier’s camera or the enlarged drone. Both share this setting.'),
        ('Doom mode (debug)', 'NO', 'YES / NO', 'A cheat: in first person and 3DIso the selected soldier never runs out of time units or energy; grenades go off in real time.', 'Insert switches the enabled Doom cheats off and back on in either view.'),
        ('Doom IDKFA', 'NO', 'YES / NO', 'Doom mode plus endless ammo in first person and 3DIso, including one-round launchers.', ''),
        ('Doom IDDQD', 'NO', 'YES / NO', 'Doom mode plus invincible soldiers. Their stat bars turn silver, including the classic HUD in 3DIso; TFTD uses darker steel for readability.', ''),
        ('Doom IDCLIP', 'NO', 'YES / NO', 'Doom mode plus noclip: in first person, walk and float through walls, doors, floors and ceilings. In 3DIso, click a destination to move straight through terrain; the unit-up/down buttons pass through floors. The destination must be on the map and free of other units.', 'Selecting a friendly unit and aiming keep their usual commands.'),
        ('Doom prime on throw', 'YES', 'YES / NO', 'In Doom mode a grenade is armed as you throw it. NO: priming pulls the pin, and the fuse burns in your hand.', ''),
        ('Doom free grenades with airburst', 'NO', 'YES / NO', 'In Doom mode a grenade flies wherever the crosshair points and bursts in the air if its fuse runs out.', ''),
        ('Doom grenade fuse (seconds)', '3', '1 to 5', 'In Doom mode, how long a grenade burns.', ''),
    ]),
    ('Experimental', [
        ('3DIso', 'NO', 'YES / NO', 'Draw the tactical map with the 3D renderer, with rotation, zoom and a free camera. Click movement, targeting and the classic HUD retain the game\'s controls.', 'Available in current builds for UFO, TFTD and OXCE mods. See the <a href="#3diso">3DIso chapter</a>.'),
        ('3DIso art', '3D', '3D / Original', 'The starting art for a new battle. F11 and the axis button change only the current battle; they preserve this default.', 'Original art is shown at the original angle. Rotating or tilting uses the 3D representation; resetting restores the chosen art.'),
        ('3DIso resolution', '2x', 'Battlescape / 2x / 3x / 4x / Display', 'Battlescape uses the tactical map\'s internal resolution; 2x to 4x draw that many times it, magnified into the display; Display draws at the display\'s resolution for the finest edges and zoomed detail. Each step takes more rendering work.', 'Separate from first-person 3D resolution. Renderer GPU is useful for Display; lower this setting if the camera is slow.'),
        ('3DIso laser sight', 'YES', 'YES / NO', 'Draw a line to the predicted impact of a direct shot in 3DIso.', 'Hold Shift in Classic aim to trace the exact point under the cursor.'),
        ('3DIso arc preview', 'YES', 'YES / NO', 'Trace the curve and landing point of a throw or arcing shot on the map.', 'Check the arc for an overhead obstacle before you throw.'),
        ('3DIso smooth transitions', 'YES', 'YES / NO', 'Fade between levels or art styles as you change floors, rotate or switch artwork.', 'For travel between soldiers and events, use 3DIso smooth jumps instead.'),
        ('3DIso 3D effects', 'YES', 'YES / NO', 'Use the 3D smoke, fire, shots, explosions, particles, cursor and path, plus the enabled markers and lighting settings.', 'Voxel units and obliteration in 3DIso need this on. Hitbox outlines work independently of this switch.'),
        ('3DIso aim', 'Classic', 'Classic / Exact', 'Classic: a shot goes as the game aims, at a unit\'s middle. Exact: at the point under the cursor. With Classic, hold Shift for an exact shot. Hold Alt to stop bullet tracking.', 'First person keeps its own Aim at exact point.'),
        ('3DIso empty space cursor', 'YES', 'YES / NO', 'Show three red lines only beyond the map or on unexplored tiles you cannot walk on. All other tiles keep the box.', 'Visible units and action cursors keep their usual markings.'),
        ('3DIso flight', 'Quick', 'Off / Quick / Smooth', 'The camera transition between 3DIso and the selected soldier\'s eyes: an immediate cut, 0.7 seconds, or 1.5 seconds. Press the view switch again during flight to reverse it.', 'Works with Battlescape and Display resolution.'),
        ('3DIso smooth jumps', 'NO', 'YES / NO', 'The camera jumps directly to a unit or event by default. Turn this on to glide between them.', 'Manual scrolling stays smooth in either mode.'),
        ('3DIso shot camera', 'NO', 'YES / NO', 'Zoom in on a shot. Smart follows single shots and holds bursts steady. Classic can track each round.', '<a href="#projectile-camera">Fixed or Alt</a> also suppresses this zoom.'),
        ('3DIso weather', 'NO', 'YES / NO', 'Show the 3D weather in 3DIso: rain, snow, blowing sand, and underwater specks and bubbles.', 'Requires 3DIso 3D effects and Particles set to All.'),
        ('3DIso flashlight', 'Off', 'Off / Soldier / Cursor', 'Press F to switch the light on or off. XMbl selects Cursor. Soldier: the selected soldier\'s flashlight shines a spot on the cursor, as in Half-Life. Cursor: a light stands at the cursor and lights round it.', 'Best at night; by day it adds little light.'),
        ('Voxel units', 'NO', 'YES / NO', 'Under Advanced, Experimental. YES: units are 3D bodies of little cubes made from their own sprites, walking and going down as their frames show. Building the models can take a few seconds. In 3DIso, enable 3DIso 3D effects too; the models work at every rotation and in both art styles.', 'What shots hit is set by Realistic hitboxes: NO the original shapes, YES the whole body.'),
    ]),
]

# ---------------------------------------------------------------------------------------------------------------------
SETTINGS = menu_sections(SETTING_DETAILS)

# On screen: the HUD's parts (numbered on the annotated picture: x%, y% from its top left) and the icons and messages.
# ---------------------------------------------------------------------------------------------------------------------
HUD_MARKS = [
    (1, 11, 9, 'ISO, HUD, INV', 'The map and back, the classic HUD, the inventory.'),
    (2, 51, 9, 'The squad', 'Your soldiers in the middle of the top bar: click to select, hover for the card with a live helmet camera, right click for the SOLDIER CAM; &#9664; and &#9654; for the previous and next. A skull marks the dead, a caduceus the unconscious, an orange alien face one under mind control.'),
    (3, 80, 9, 'LIGHT, END and the rest', 'The suit light, NIGHT VISION, the end of the turn, and when the soldier has them SUIT FLY and a tank\'s TURRET (the view turns the turret alone).'),
    (4, 85, 22, 'The compass', 'Your heading under the white arrow, the way the soldier faces (a yellow triangle), and a shot\'s turn and its cost.'),
    (5, 44, 46, 'The crosshair', 'Its shape is the fire mode; the accuracy line under it; the shot info beside it (mode, hit chance, time units, the other costs below); the name of the unit pointed at under all that. A little green door at its left: it\'s on a door. A blue shield at its lower left: your strike did no harm. To its left: the range (setting Rangefinder), and OFF or BLOCKED when the shot previewed won\'t land under it.'),
    (6, 27, 76, 'The soldier', 'Rank and name, what matters now (KNEELING, BURNING, WOUNDS, PANIC), a line per hand with its ammo (a cannon or launcher says the loaded kind: [AP], [HE], [IN]), the four stat bars, and a mod\'s mana as a thin bar under them.'),
    (7, 66, 84, 'The weapon in hand', 'Built in 3D from its inventory picture, its barrel on the line to the crosshair; your shots leave its muzzle.'),
    (8, 92, 61, 'The enemies in sight', 'A button for each, in a column at the right, and a numbered marker above its head. Their colours show visibility and the Enemy markers setting: click the button, or press 1 to 0, to turn to it.'),
]
# Full 1280x800 battle capture. Each pin is (label x/y, pointer x/y), in screenshot pixels.
# Repeating 15 identifies both hand panels; 16 and 17 sit below the image to leave the HUD legible.
ISO_HUD_MARKS = [
    (1, [(24, 50, 24, 26)], '3D', 'Enter the selected soldier\'s first-person view. F8 or V returns to 3DIso; the 3DIso flight setting controls the transition.'),
    (2, [(70, 50, 70, 26)], 'INV', 'Open the selected soldier\'s inventory.'),
    (3, [(116, 50, 116, 26)], 'Axis button: reset / art', 'From a rotated, tilted, zoomed or free-camera view, return to the original angle, tilt and zoom. At that angle and size, switch between 3D and original art for this battle. F11 does the same.'),
    (4, [(162, 50, 162, 26)], 'FREE', 'Toggle the free camera. While on, right-drag to turn and tilt and middle-drag to pan. Roll the wheel to zoom or hold Ctrl and roll to change floors. Turning FREE off keeps the view. Right-click FREE to return to the original angle, tilt and zoom.'),
    (5, [(214, 50, 214, 26)], 'Curved arrows', 'Rotate the view a quarter turn in either direction. They move the camera without spending time units.'),
    (6, [(640, 50, 640, 26)], 'Squad bar', 'Click a numbered soldier button to select them; the arrows at either end select the previous or next soldier. Hover for a soldier card, or right-click a soldier button for their camera. Right-click an end arrow or scroll over it to browse the strip without changing the selected soldier. Soldier readiness adds the small bars below the numbers.'),
    (7, [(1232, 160, 1232, 126)], 'Compass', 'Shows the camera\'s orientation and the selected soldier\'s facing. With Compass enabled, it appears when the 3DIso view is rotated or tilted.'),
    (8, [(448, 658, 448, 690)], 'Move the unit up / down', '<b>Upper / lower:</b> move the selected unit one level up / down when its movement rules allow it, such as swimming, flying or using a grav lift. These are unit actions and can cost time units.'),
    (9, [(512, 658, 512, 690)], 'View the level above / below', '<b>Upper / lower:</b> change the map level being viewed. This moves the view, not the soldier.'),
    (10, [(576, 658, 576, 690)], 'Minimap / kneel', '<b>Upper:</b> open the minimap. <b>Lower:</b> kneel or stand, paying the normal time-unit cost.'),
    (11, [(640, 658, 640, 690)], 'Inventory / centre', '<b>Upper:</b> open inventory, like INV at the top. <b>Lower:</b> centre the view on the selected unit.'),
    (12, [(704, 658, 704, 690)], 'Next unit / mark done', '<b>Upper:</b> select the next unit; right-click for the previous one. <b>Lower:</b> mark the current unit as done and select another, skipping the marked unit in normal cycling. Right-click the lower button to undo the last such selection.'),
    (13, [(768, 658, 768, 690)], 'Links or layers / options', '<b>Upper:</b> open OXCE\'s extended links menu, or toggle the multi-level map view when that menu is disabled in options. <b>Lower (?):</b> open the pause/options menu, also available with Esc.'),
    (14, [(832, 658, 832, 690)], 'End turn / abort', '<b>Upper:</b> end your turn. <b>Lower:</b> open the abort-mission screen.'),
    (15, [(368, 658, 368, 694), (912, 658, 912, 694)], 'Left and right hand', 'Left-click a hand to choose a weapon or item action. The numbers show ammunition or charges. Right-click toggles that hand\'s reaction-fire selection; its marker is separate from akimbo.'),
    (16, [(470, 827, 470, 800)], 'Time-unit reserves', 'The four small buttons reserve no TU, a snap shot, an aimed shot or an auto shot. The kneeling icon also reserves TU for kneeling. Right-click the narrow control to their left to expend all remaining TU.'),
    (17, [(704, 827, 704, 800)], 'Soldier and stats', 'Rank, name, time units, energy, health and morale. Click the panel for detailed unit stats; right-click to change the name display.'),
    (18, [(1178, 39, 1218, 17)], 'END', 'End the whole squad’s turn, just like Backspace or the classic End Turn button. A special launch control can temporarily take its place.'),
]
CROSSHAIRS = [('Snap', 'An open cross'), ('Aimed', 'A scope ring'), ('Auto', 'Brackets, a dot per round'), ('Throw', 'An arc onto a ring'),
              ('Launch', 'A diamond'), ('Melee', 'Claw marks'), ('Psi', 'Rings spreading out'), ('Use, prime', 'A box'),
              ('A hit', 'White ticks on the diagonals'), ('A kill', 'Longer red ticks'), ('No harm', 'A small blue shield, lower left'),
              ('A door', 'A little green door, at the left')]
SIGNS = [
    ('The crosshair\'s colour', 'Yellow: you can do it. Red: you can\'t (time units, ammo, range). Purple: psi. Grey: not your move.'),
    ('The shot info', 'SNAP 40% 15TU: the fire mode, the hit chance (green; yellow with range or sight penalties; red when it can\'t be taken) and the time units; a melee blow\'s hit chance (MELEE 23% 4TU) as the map\'s action menu gives it. With two guns DUAL (round by round), VOLLEY (both at once) or IN TURN (an arcing pair, gun after gun) in front. A guided missile being aimed on the map, back in 3D: WAYPOINTS 3/9, those placed of the most its launcher takes.'),
    ('The other costs', 'EN 6 STUN 2 under the shot info: energy, health, stun, morale, mana. A cost you can\'t pay is red, and the game would refuse the action.'),
    ('Shot damage', 'With the setting <i>Shot info</i> on Damage or Full: the shot\'s damage range under the hit chance, as the map shows it with Alt, in the damage type\'s colour.'),
    ('The accuracy line', 'A green line under the crosshair, a notch up at each end: with the game\'s own targeting bright as far to either side as a successful roll can stray, and dotted on out to where a miss can; in FPS style the spread, widening as you fire. Grey when it\'s not your move.'),
    ('Hits, kills, no harm', 'A hit: white ticks on the crosshair\'s diagonals and a tick heard, the unit flashing and flinching back; a downed one too, bleeding on the floor. A kill: longer red ticks and a double tick. A strike that did no harm (armour, a zero roll, full resistance): a small blue shield at the crosshair\'s lower left and a duller tick.'),
    ('A door', 'A little green door at the crosshair\'s left: the first wall its line meets is a door you have seen, a swinging door or a UFO\'s (teal under TFTD\'s sea). <kbd>O</kbd> opens it from where you stand, if it\'s in reach.'),
    ('The trajectory', 'A light cyan arc for a throw or an arcing shot, a diamond where it lands; a thin red laser for a straight shot, a bright dot where it meets something. Yellow: forced (it goes whatever is in the way). Dim dotted red: the game will refuse it.'),
    ('Unit names', 'The unit under the crosshair, by name or race: green X-COM, red aliens, yellow civilians.'),
    ('Downed unit icons', 'Over an unconscious body: a flame (burning), a drop (bleeding), a bolt (shock), Zz (out cold).'),
    ('Damage numbers', 'With the setting <i>Damage numbers</i>: over a unit just hit, 12 in red (the health it lost), 2 in blue (the armour it wore off), 5 in purple (stun), a grey 0 for a hit the armour stopped.'),
    ('Hitboxes and facing rings', 'Outlines of what a shot can really hit (setting <i>Hitboxes</i>); with <kbd>Left Alt</kbd> a ring and arrow round every unit in sight, the way it faces.'),
    ('Enemy markers', 'Numbers over the aliens the squad sees, as their buttons at the right: red, this soldier sees it; green, only the squad does; yellow, out of his sight but in a clear line of fire; blue and purple over your own wounded and those about to pass out. The keys 1 to 0 turn to them.'),
    ('Lift arrows', 'Purple arrows and LIFT PLATFORM on a grav lift or a ladder: the ways it goes. Arrows left of the compass show where W climbs.'),
    ('Under the compass', 'SPRINT (green while running, grey when the soldier can\'t), EN PASSANT, TURN 1 TU, SHOT +1 TU, NO TU.'),
    ('At the right', 'SCOPING 2.6x while zooming.'),
    ('Warnings', 'UNSAFE LANDING! PUSH AGAIN at a ledge over ground no one can walk on; when <kbd>R</kbd> loads nothing, why: Already loaded, No spare clip for this weapon, Not enough time units to reload; the game\'s own warnings (No Line of Fire!, Out of Range!), on the warning line.'),
    ('Banners', 'ENEMY SPOTTED!, HIDDEN MOVEMENT, BURNING, YOU HAVE A MENTAL BREAKDOWN, BERSERK, TURNED INTO A ZOMBIE.'),
    ('Camera cards', 'A soldier\'s helmet camera popping up: TARGETED, HIT, MIND CONTROLLED, FIRING, WATCHING, DECEASED, UNCONSCIOUS. A blinking red dot and now and then a bad signal or static: it\'s a camera, not your view. SIGNAL LOST when the soldier you look through falls.'),
    ('The info panel\'s right side', 'DOOM MODE while the cheat is on (IDDQD, IDKFA or both in its place with those); with IDDQD the stats turn silver.'),
]

# ---------------------------------------------------------------------------------------------------------------------
# Features: (id, title, pictures [(file, caption)], keys, what it is, how it plays)
# ---------------------------------------------------------------------------------------------------------------------
FEATURES = [
    ('aim', 'Aiming, by the crosshair', [('sky_edge.png', 'On the open sky at the map\'s edge, the laser runs to the crosshair and the hit chance shows'), ('peek_fps.png', 'FPS style: leaning out past a wall\'s end, the round leaves from the eye')],
     'Left button, <kbd>Z</kbd> <kbd>X</kbd>, wheel',
     'With <i>Aim at exact point</i> a shot goes for the very voxel under the crosshair, or on the open sky for the air on its line. If the line from the gun is blocked, the game\'s other muzzle points are tried (left and right with OXCE\'s <i>Off-centre shooting</i>), then the game\'s own aim, as a click on the map does. With <i>Weapon in hand</i> on, <i>Show trajectory → All</i> draws the aiming laser through smoke. Cover still blocks the line and smoke still obscures units. With the game\'s own targeting the round leaves from the soldier\'s weapon, not the eye: when it won\'t land under the crosshair the laser is drawn dimmed and a red <b>OFF</b> shows left of the crosshair (<b>BLOCKED</b> if the game would refuse the shot). <i>Close range: from the eye</i> makes a shot at something within two tiles leave from your eye instead. <i>Rangefinder</i> shows the tiles to what you look at (Digital), or a scope\'s scale to read a standing unit\'s range off (Analogue); the key <i>Range (hold)</i> shows it while held.',
     'With the game\'s own targeting it is the map\'s rules with a finer click. In FPS style the round leaves from your eye: what you see past a corner, you can hit. With <i>Realistic hitboxes</i> a unit is hit, and seen, where its picture shows: between the legs is a miss, a gun held out a hit.'),
    ('line', 'The accuracy line', [('accuracy_line_111.png', 'The game\'s own targeting (left): bright as far as a hit strays, dotted out to where a miss can. FPS style (right): the spread of a burst')],
     '', 'A green line under the crosshair, a notch up at each end, as wide as a round can land to either side. With the game\'s own targeting: bright as far as a successful roll can send the round, by the game\'s own roll, and dotted on out to where a miss can stray. In FPS style: the spread 95% of the rounds land in, widening with the bloom as you fire.',
     'A successful roll in X-COM strays little, mostly sideways; a miss strays far: the bright part and the dotted ends. The hit chance says how often you get which.'),
    ('marks', 'Hits, no harm, a door', [('crosshair_marks.png', 'A little green door left of the crosshair, on a room\'s door (left); a blue shield at its lower left: a round that didn\'t get through an armoured Sectoid (right)')],
     '', 'The crosshair says what your last strike did and what it\'s on. A hit: white ticks on its diagonals and a tick heard, the unit flashing (with <i>Muzzle flashes</i>) and flinching back; a downed unit flashes too, and bleeds on the floor. A kill: longer red ticks and a double tick. A strike that did no harm (armour, a zero roll, full resistance): a small blue shield at its lower left and a duller tick. A door: a little green door at its left when the first wall its line meets is a door you have seen.',
     'Know at once whether a round did anything, and whether <kbd>O</kbd> will open what you look at.'),
    ('akimbo', 'Akimbo', [('ufo_akimbo_both_lasers.png', 'Two laser pistols, both lasers showing'), ('ufo_akimbo_on_the_map.png', 'Akimbo on the map: two mini targets in each hand\'s box, in turn')],
     '<kbd>Y</kbd>, <i>Akimbo style</i>, <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+click on the map',
     'A gun in each hand fires both (the setting <i>Akimbo</i>, Full or 1H): round by round in turn, or together in a volley for straight shots, each its own burst, each 20% less accurate, for the dearer gun\'s shot and a tenth. On the map Ctrl+Shift+click a hand\'s weapon marks the pair.',
     'More rounds for your time units, worse aim; no aimed shots with two guns. In turn a burst can drop one alien and go on to the next.'),
    ('lean', 'Lean and peek', [('lean_tilt.png', 'Leaning out with Tilt, round a corner')],
     '<kbd>Left Shift</kbd> + <kbd>A</kbd> / <kbd>D</kbd>',
     'The eye moves up to six voxels to the side and a little lower, stopping short of walls and of anyone in sight; with Tilt the view tilts too. A shot from a lean leaves from that side: the game\'s own off-centre point (its own targeting) or your eye (FPS style).',
     'You see the street round the corner, but who is spotted is still the game\'s call: a peek never shows a hidden alien.'),
    ('move', 'Walking, jumping, falling', [('landing_warning.png', 'TFTD: a step towards the sea stops at the edge, UNSAFE LANDING! PUSH AGAIN'), ('sprint_dusk.png', 'Sprinting down a street at dusk')],
     '<kbd>W</kbd><kbd>A</kbd><kbd>S</kbd><kbd>D</kbd>, numpad, <kbd>Space</kbd>, <kbd>Caps Lock</kbd>, <kbd>`</kbd>',
     'Walk freely or tile by tile, every tile at its time units. Space vaults low obstacles for 30 TU; walking off a ledge falls to the level below, with injury only when Fall damage is enabled. A step onto ground no one can walk on, or where no step leads on, asks first. Walking diagonally costs a diagonal step\'s time units, as on the map. <i>Compass: step costs</i> (off by default) writes what a step each way, a level up or down and a turn would cost, round the compass. A hop on the spot costs 1 time unit. With <i>Jump over low obstacles</i>, Jump while walking forwards or sideways into a fence, table or crate up to 15 voxels high takes the soldier over it for 30 time units; not backwards. <i>Fall damage</i> is a setting of its own: with it off, a step off a ledge lands unhurt.',
     'Slopes and craft ramps, including the Triton wings, are normal movement in both directions. With Fall damage on, release and push again to step off a ledge, or press B again to cut flight in midair. Use Page Down to descend under power. Sprint costs less time and more energy, and keeps moving when an enemy appears; being shot at stops the walk.'),
    ('fly', 'Lifts, ladders and flight', [('ufo_flight_climb_arrow.png', 'A flying suit: the arrow left of the compass lit yellow, W climbs')],
     '<kbd>Page Up</kbd> <kbd>Page Down</kbd>, <kbd>B</kbd>, <kbd>W</kbd> looking up',
     'Ride a grav lift, climb a ladder, fly with SUIT FLY on: W looking up climbs, looking down sinks, each level paid as on the map. Purple arrows show the ways. Flight stays on through a save and a load, and when you touch down: Page Down on the ground switches it off. With <i>Particles</i>, motes and streaks of light rise from a grav lift\'s floor.',
     ''),
    ('tank', 'Tanks and their turrets', [],
     'TURRET on the top bar; <i>Turret only (tanks)</i> (set a key)',
     'A tank with a turret gets a TURRET button on the top bar, off at first. On, turning the view turns the turret alone, by the game\'s own turret turn and at its cost (with <i>Turning costs TU</i>), the hull staying as it is; off, the whole tank turns. Each tank keeps its switch in the save. A tank has no hands, so no weapon is drawn at the bottom of the view; the crosshair, aiming and firing work as with any gun.',
     'In the big mods (XPiratez) a tank\'s own turn can cost far more than its turret\'s.'),
    ('doors', 'Doors', [],
     '<kbd>O</kbd> or the right button, or walk into it',
     'Doors open as you walk into them, or with O or a right click from where you stand (the one you look at). They swing to where the game has them; UFO doors slide. Glass doors are seen through, while they swing too. A little green door left of the crosshair says it\'s on a door you have seen.',
     'Open a door without stepping into the room behind it.'),
    ('melee', 'Melee, medi-kits and items', [('ufo_medikit_teammate.png', 'A medi-kit by the crosshair: USE: and the teammate\'s name'), ('ufo_motion_scanner.png', 'The motion scanner held up: the sweep going out, two blips behind the soldier')],
     'Left button in the melee or use mode',
     'Melee strikes what\'s under the crosshair: a blow swings, lunges and jolts. A medi-kit treats whoever you look at, next to you; aiming at nothing, yourself. The motion scanner is held up at the bottom of the view (one look from where it was used, or live with Live motion scanner), turning as you look round, a ring sweeping out with a whoop and a pip for each movement it finds; the mind probe to its screen; priming opens the timer at once. Someone unconscious carried in a hand is named on the hand line; a carried body is drawn bigger, as over the shoulder.',
     ''),
    ('throw', 'Throwing and grenades', [('airburst.png', 'Doom free grenades: an airburst over a field')],
     'Fire mode throw or prime; <kbd>T</kbd> for a flare',
     'Anything in a hand can be thrown along the game\'s arc (the cyan path shows it). Aimed at the open sky, a throw or an arcing shot goes through the air on the crosshair\'s line and comes down wherever that arc falls. In Doom mode grenades burn in real time, and with free grenades fly wherever the crosshair points and burst in the air.',
     ''),
    ('zoom', 'Zoom', [('scope_night.png', 'SCOPING at night, the blue scope cross on the crosshair')],
     'The right button, held (or a key you give <i>Zoom</i>)', 'The view glides in four times closer (eight with Space held too), the weapon lowers, the mouse slows.', 'Only the picture: the shot and its odds don\'t change.'),
    ('light', 'Light and night', [('night_vision_laser.png', 'Night vision: the laser sight light in the goggles')],
     '<kbd>F</kbd>, <kbd>N</kbd>, <kbd>T</kbd>, <kbd>L</kbd>',
     'Your flashlight (on F, a tight spot on the crosshair), night vision (all green, or with <i>Futuristic night vision</i> units and items in their own colours), red tactical flares, and the game\'s suit light (L). Light and shadow come from lamps, the sun, your flashlight and flares, a unit lit by a flare throwing a long soft shadow; indoors (a roof overhead, or rock) no sun shines, and rooms are lit by their own light, as on the map. Flames\' colours blend from frame to frame.',
     'The flashlight and flares light only your view; the suit light is the game\'s, and lets aliens see your soldiers at night.'),
    ('smoke', 'Smoke', [('smoke.png', 'Modern smoke: soft see-through clouds')],
     '', 'Smoke is drawn as the map draws it. Modern: soft clouds you see through. Original: the game\'s own dots. Neither hides more than <i>Smoke opacity</i> (80% by day, 45% at night; 0% no smoke, 100% opaque). The game hides units in smoke, not the world: an enemy your soldier can\'t see through it isn\'t drawn, only its marker. Heat vision sees smoke thinner. <i>Smoke opacity</i> and <i>Night smoke opacity</i> go from 0% (no smoke drawn) to 100% (opaque) for both looks, and smoke over smoke never hides more than the setting.',
     'What you see matches what your soldier sees: an alien only a squadmate spots stays hidden in the cloud.'),
    ('cams', 'Helmet cameras', [('soldier_cam_dusk.png', 'A SOLDIER CAM at dusk'), ('map_camera.png', 'The map camera on the isometric map'), ('killed_in_action.png', 'Killed in action: the picture turns red, then breaks into static, SIGNAL LOST')],
     'Hover a soldier\'s button; right click for the SOLDIER CAM; the wheel over a button; <kbd>]</kbd> on the map',
     'Every soldier\'s helmet camera, live: on their card, big as the SOLDIER CAM, or over the map (setting <i>Map camera</i>), with a blinking red dot, now and then a bad signal or static, worse on hard missions (lighter, or none, with <i>Camera artifacts</i>). With the cursor free, the mouse wheel over a soldier\'s button steps the card or the SOLDIER CAM through the squad. When the soldier you look through falls, the picture turns red and breaks into static: SIGNAL LOST. With <i>Cameras see as the eyes</i> a camera sees through smoke with the soldier\'s heat vision, as the 3D view does.',
     'See what each soldier sees; aim on the map with a soldier\'s eyes beside it.'),
    ('deaths', 'Quick deaths', [('ufo_quick_death_card.png', 'The soldier looked through is down: the view goes on with the next one, while the fallen soldier\'s card, DECEASED, shows his last look')],
     '', 'With <i>Quick deaths</i> a unit killed or knocked out is down at once: a burst fires on through it to whoever stands behind, several fall together, each fall on its own, at the game\'s pace, in 3D and on the map. When the soldier you look through goes down, their fall plays on their camera card while the view goes on to the next soldier at once.',
     'The pace of a shooter: chaingun through a group without waiting for each fall.'),
    ('aliens', 'The aliens\' turn', [('under_fire.png', 'Under fire in the aliens\' turn')],
     '', 'Stay in 3D for the aliens\' turn: the view cuts to a soldier firing back or to the nearest one who sees a moving alien; camera cards pop up for soldiers shot at, hit, mind controlled or going down.',
     'Watch the reaction fire you set up.'),
    ('ghosts', 'Ghosts: lifts, racks, catwalks, sludge', [('ufo_shop_racks.png', 'UFO\'s shop racks as ghosts in their real shape'), ('piratez_catwalk.png', 'XPiratez: a catwalk\'s grating overhead, its rest a ghost'), ('piratez_sludge.png', 'XPiratez: the sewer\'s sludge, a soldier wading in it to the thighs')],
     '', 'Some parts the map draws have no shape, or only a few voxels, in the game\'s data. They show as see-through ghosts of their art: ladders and lift pads, the shops\' racks, the rest of fences, railings and catwalk gratings, and the surface of liquid over a floor (XPiratez\'s sewers). The game\'s own voxels stay solid. A big object without a shape that no one can walk through (a console, a rack of machines) is built as a solid body from its art. A pool\'s water without a shape fills its tiles. Posters hang clear of their wall and show from inside the room. A machine that lights its room is an object in its tile, not a flame.',
     'Ghosts are pictures: shots, sight and walking go through them as the game says.'),
    ('glass', 'Windows and glass', [('ufo_window_glass.png', 'A house\'s window from inside: the garden and the street behind it a little paler'), ('ufo_glass_shatters.png', 'A round through the window: shards over the garden')],
     '', 'Windows and glass walls the map sees through are glass in 3D, tinting what\'s behind them; a plain opening, a barn\'s window, stays open. A round, a pellet or a thrown item through a window, or a blast beside it, shatters the glass: shards fall, a crack is heard, and the window stays open for the rest of the battle, kept in the save. A glass wall the game blows in throws its shards too. A tactical flare bounces off real glass and shatters the glass in a house\'s window. A destroyed wall that had a window is the game\'s rubble only.',
     'Only the look: rounds and sight go through as the game has them.'),
    ('sea', 'The sea, and under it', [('tftd_sea_past_the_edge.png', 'TFTD: the sea rolling in waves past an island\'s edge'), ('tftd_ruins.png', 'TFTD: ruins on the seabed, bubbles rising, light rippling over the sand')],
     '', "Terror From The Deep's sea rolls in waves and extends past the map's edge. Underwater there are bubbles, drifting marine snow and caustic light. The shallowest depth keeps its familiar atmosphere; the two deeper levels use TFTD's depth palettes for darker water and haze. This applies in first person and 3DIso. Underwater, the Jet Harpoon fires a small bubble burst; the Gas Cannon releases a much denser gas cloud and pressure burst. On land they retain their normal firing effects; the Dart Pistol keeps its existing effect.", 'Bubble muzzle effects require Muzzle flashes and Particles; in 3DIso also enable 3DIso 3D effects. These visual changes leave weapon damage and ammunition rules unchanged.'),
    ('sky', 'The sky over the battle', [('ufo_snow_cloud.png', 'UFO: the Skyranger in falling snow, under a grey deck of cloud'), ('piratez_earth_orbit.png', 'XPiratez: the Earth below a space station, its clouds drifting')],
     '', 'Each battle gets the sky of its weather and its place. Rain and snow fall from a grey deck of cloud, with no sun, moon or stars and no sun shadows. Space and orbit are black and full of stars, the Earth below XPiratez\'s stations; the Moon has the Earth\'s disc in its sky; Mars is butterscotch by day; the Shadowlands lie in a violet void. The big mods\' seas run on past the map\'s edge as TFTD\'s does, and their underground maps (metros, sewers, crypts, lairs) lie under rock.',
     ''),
    ('shotguns', 'Shotguns', [('shotgun_pellets_map.png', 'Pellets in flight on the map')],
     '', 'Every pellet lands on its own, and each flies beside the round and hits as it gets there.',
     'No more "shotgun void": a miss by the lead pellet no longer takes the whole blast with it.'),
    ('bars', 'Stat bars', [('stat_bars.png', 'A soldier at 60 morale of 100: the game\'s own bars (left), morale full; Scaled (right), what\'s gone shows')],
     '', 'With <i>Scaled</i>, one unit’s huge energy reserve leaves every other bar alone. <i>Percent</i> always fills the bar at maximum. <i>Game’s own</i> clips values that exceed its width.', 'At 150 of 200 health, the bar is three-quarters full.'),
    ('markers', 'Enemy and wounded markers', [('enemy_markers_112.png', 'A street at dusk: enemies marked red (seen), yellow (hidden in the smoke, but a clear shot) and green (seen only by the squad)'), ('wounded_markers_112.png', 'TFTD: our own wounded marked in blue, one about to pass out in purple')],
     'Settings <i>Enemy markers</i> and <i>Wounded markers</i>',
     'Numbered arrows over the units the game gives a button at the right, in that button\'s colour, as on the map. Enemies: <b>red</b>, the soldier you look through sees it; <b>green</b>, only the squad does; <b>yellow</b> (with <i>Enemy markers</i> at Clear shot), one of the green ones this soldier has a clear line of fire to, hidden in smoke, the dark or camouflage. Your own: <b>blue</b>, wounded; <b>purple</b>, about to pass out. A body out cold has its marker where it lies.',
     'Who to shoot, who to patch up, without leaving the soldier\'s eyes.'),
    ('damage', 'Damage numbers', [('damage_numbers_112.png', 'TFTD: a hit\'s damage rising over a Calcinite on a cruise ship\'s deck')],
     'Setting <i>Damage numbers</i> (off by default)',
     'When a unit is hit, numbers rise over it and fade in a second and a half, in 3D and on the map: the health taken in <b>red</b>, the armour worn off the side that was hit in <b>blue</b>, the stun in <b>purple</b>, what an energy shield lost in white (the big mods\' shields), and a grey <b>0</b> when the armour stopped it all. They are drawn over everything, so a unit partly behind cover still shows its number.',
     'See at once whether a weapon gets through.'),
    ('far', 'Seeing far, and what you haven\'t seen', [('long_view_112.png', 'A town out to 200 tiles, the unseen in mist'), ('wall_paint_112.png', 'A brick house from behind, in its own brick')],
     'Settings <i>View distance</i>, <i>Unseen terrain</i>, <i>Fog of war in 3D</i>',
     '<i>View distance</i> reaches 60 to 200 tiles, with a slight mist over the last stretch. <i>Unseen terrain</i> draws what your squad hasn\'t explored as plain slate shapes in a mist, as darker shapes in a fog, or as it is (units and items there stay hidden either way). With <i>Fog of war in 3D</i> off, what the view itself sees within your soldiers\' sight is drawn as seen: the floor below the stairs shows as you look at it. A wall\'s face the map never shows takes the paint of the side it faces: a house from behind is its outside, not its rooms\' wallpaper.',
     'The long, clear view: <i>View distance</i> 200, <i>Distance haze</i> Clear, <i>Unseen terrain</i> Visible. As the map plays: <i>Fog of war in 3D</i> As map.'),
    ('hitboxes', 'Hit as drawn', [('hitbox_outlines_112.png', 'TFTD: the squad and two Aquatoids outlined as the shots test them')],
     'Settings <i>Realistic hitboxes</i> and <i>Hitboxes</i>',
     'With <i>Realistic hitboxes</i> a unit is hit exactly where its picture shows, between two tiles while it walks or flies, by arrows and other arcing shots too. <i>Hitboxes</i> (Off, Aimed at, Blink, Always) outlines what the shots really test, in the colour of the unit\'s side; <i>Glowing outlines</i> makes the outline shine. The outlines keep their colours under night vision.',
     'Also works in 3DIso at every rotation and with original or 3D art. The hovered selection cursor is separate: it marks a tile and pulses in a friendly unit’s status colour.'),
    ('sounds', 'Ambient sounds', [],
     'Setting <i>Ambient sounds</i>',
     'Rain, wind and the fires near you, made by the game itself: rain in the jungle, wind in snow and blowing sand, in slow gusts. Under a roof it is muffled, the rain drumming above you; a fire crackles from its side.',
     ''),
    ('gpu', 'On the graphics card', [('gpu_street_114.png', 'A street at dusk, Renderer GPU with everything on: true colour, smooth light, soft shadows, a shadow from every lamp, ambient occlusion, coloured lights, light shafts')],
     'Settings <i>Renderer</i>, <i>3D resolution</i>, <i>HUD scale</i>, and the finer picture\'s (all off by default)',
     '<i>Renderer</i> GPU has the graphics card draw the 3D world and the units and effects in it: the same picture as the CPU\'s, much faster on a big screen; the CPU takes over by itself where a card can\'t. <i>3D resolution</i> draws the world as fine as the HUD, the battlescape or the display itself; <i>HUD scale</i> sizes the HUD on a big screen. On the card the picture can be finer than the old game\'s: <i>Supersampling</i>, soft shadows and shadows from every lamp (<i>Shadows</i>), <i>Ambient occlusion</i>, <i>Surface relief</i> (walls and floors show the relief their drawings suggest); and with <i>True colour</i>, past the palette\'s 256 colours: <i>Smooth colours</i> (no dither dots), <i>Coloured lights</i> (shots, explosions and fires light what is round them), <i>Reflections</i> (the sea mirrors the sky) and <i>Light shafts</i> (beams in smoke, and under the sea).',
     'A big screen: <i>Renderer</i> GPU and <i>3D resolution</i> Display. The old game\'s look, only faster: leave the rest off.'),
    ('perf', 'Performance', [],
     '', '<i>Renderer</i> GPU is the big one where there is a graphics card. On the CPU, <i>Pixel size</i> 2 or 3 colours a block of pixels per ray, much faster on big screens; <i>Shadows</i> and <i>Particles</i> off help slow machines; the frame rate cap is the game\'s own.', ''),
]

# The gallery at the end: the collages (pages/img/gallery/), (file, title, caption)
GALLERY_IMG = 'img/gallery/'
GALLERY = [
    ('mars_116.png', 'Blood on Mars: 1.16', 'Cydonia under the stars: a shot at a wounded Sectoid in a pyramid\'s doorway, its green blood across the red sand, a squadmate in a power suit standing in their own blood, a Cyberdisc beside them.'),
    ('street_114.png', 'On the graphics card: 1.14', 'A street at dusk drawn by the graphics card with every new setting on: true colour, smooth light, soft shadows, a shadow from every lamp, ambient occlusion, coloured lights, light shafts.'),
    ('collage_112.png', 'Who\'s hurt, who\'s hidden: 1.12', 'A town out to 200 tiles with the unseen in mist, our wounded in blue and purple in an alien colony (TFTD), enemies in the buttons\' colours at dusk, a hit\'s damage rising on a cruise ship\'s deck (TFTD), a house from behind in its brick, the squad and two Aquatoids outlined as the shots test them (TFTD).'),
    ('collage_111.png', 'Under the right sky: 1.11', 'Snow under cloud, the Earth from orbit (XPiratez), the sea floor (TFTD), deep woods (X-Com Files), Cydonia, the city of T\'leth.'),
    ('collage_108.png', 'Field report 1.08', 'Terror From The Deep\'s sea past an island\'s edge, XPiratez\'s blunderbuss and two guns at once, a spray burst marked, akimbo in 3D and on the isometric map, a Gill Man on an island, and the map camera over the battle.'),
    ('collage_more.png', 'More from 1.08', 'The open sky at the map\'s edge, a peek past a corner in FPS style, the accuracy line, the landing warning by the sea, wading in XPiratez\'s sludge, the shop\'s racks as ghosts, a tilted lean, smoke, a grenade\'s arc.'),
    ('collage_moments.png', 'Moments', 'Under fire, a soldier cam at dusk, a sprint down an empty street, night vision, an airburst, a rocket in the street, aquanauts with vibro blades, the ruins on the seabed, and the end of a signal.'),
]

# ---------------------------------------------------------------------------------------------------------------------
CONTROLLERS = '''<section id="controllers" class="sec gutter"><div class="col">
<h2>Controllers and the mini keyboard</h2>
<div class="row"><p class="intro">Connect an Xbox or PS4 gamepad over USB or Bluetooth. Native controller support is on by default with the mod. Use Steam Input's <b>Gamepad</b> layout for a Steam Controller, with its right trackpad mapped to the right joystick.</p>
<p class="note">Using a Steam Deck? Follow the <a href="#deck-controls">Deck layout and wheel instructions</a>. The table below describes the standard Gamepad layout.</p>
<div class="table-wrap"><table><thead><tr><th>Xbox / PS4</th><th>Menus and isometric views</th><th>First-person look</th></tr></thead><tbody>
<tr><td>Left stick</td><td>Pointer (map edges scroll)</td><td>Walk / strafe</td></tr>
<tr><td>Right stick</td><td>Scroll / mouse wheel</td><td>Analog look</td></tr>
<tr><td>A / Cross, RT / R2</td><td>Left click</td><td>Fire / confirm; one shot or burst per press</td></tr>
<tr><td>LT / L2</td><td>Right click</td><td>Cancel / nearby door; hold to zoom</td></tr>
<tr><td>B / Circle</td><td>Back / Escape</td><td>Kneel / stand</td></tr>
<tr><td>X / Square</td><td>Right click</td><td>Reload</td></tr>
<tr><td>Y / Triangle</td><td>Inventory in battle</td><td>Inventory</td></tr>
<tr><td>LB/RB / L1/R1</td><td>Previous/next soldier in battle</td><td>Previous/next soldier</td></tr>
<tr><td>Back / Share</td><td>Enter first person from battle</td><td>Return to isometric</td></tr>
<tr><td>Start / Options</td><td>Back / Escape</td><td>Options</td></tr>
<tr><td>R3</td><td>Resume first-person look</td><td>Free the pointer for the HUD</td></tr>
<tr><td>L3</td><td>&mdash;</td><td>Jump</td></tr>
<tr><td>D-pad up/down</td><td>Map level; fine pointer movement in menus</td><td>Climb / descend</td></tr>
<tr><td>D-pad left/right</td><td>3DIso rotation; fine pointer movement in menus</td><td>Hand action menus</td></tr>
</tbody></table></div>
<p>Use the pointer for the remaining HUD commands. Most shortcuts follow your keyboard bindings. Options &rarr; 3D VIEW &rarr; Advanced &rarr; Controller has deadzone, pointer speed, look speed and invert look. Release the controls after changing screens, reconnecting or returning focus: input resumes from neutral.</p>
<h3>Text entry</h3>
<p>Select a text field with the controller to open the mini keyboard. Stick/D-pad selects a key; A/Cross types; X/Square erases; Y/Triangle changes case; shoulders move the caret. Start or Done accepts as Enter would, including saving a named save or applying a search. B/Circle cancels the draft. Numeric restrictions and field width still apply. On the Steam Deck, Steam's own keyboard opens instead, however the field was selected, and closes when it is done.</p>
<figure class="screen"><a href="img/guide/controller-keyboard.png"><img src="img/guide/controller-keyboard.png" width="1280" height="800" alt="Built-in controller keyboard with a text preview, highlighted key, letters, symbols and editing buttons" loading="lazy" decoding="async"></a><figcaption>The mini keyboard uses a consistent palette in UFO and TFTD. It has Latin letters, digits and punctuation; physical keyboards can still enter supported Unicode text.</figcaption></figure>
<p class="note">The native Mac engine has been exercised with SDL virtual gamepads and a real battle save. Physical Xbox, PS4 and Steam Controller hardware still needs playtesting; detection depends on your OS and controller driver. See the <a href="https://github.com/b0realis/OpenXcom3D/blob/main/docs/CONTROLLERS.md">full controller guide</a>.</p>
</div></div></section>'''

ISO3D = '''<section id="3diso" class="sec gutter"><div class="col">
<h2>3DIso</h2>
<p class="intro">The tactical map, drawn by the 3D renderer: rotate, tilt and zoom the battlefield, then fly into a soldier's eyes and back. You still select units, click destinations and choose shots through the classic Battlescape HUD. It works with UFO, TFTD and OXCE mods, including The X-Com Files and X-Piratez.</p>
<div class="row">
<div class="note"><p><b>3DIso is in 1.17 and newer.</b> No separate game data or mod installation is needed to enable the view.</p></div>
<div class="shots iso-shots">
  <figure class="wide">
    <a href="img/guide/3diso-rotated-tftd.png"><img src="img/guide/3diso-rotated-tftd.png" width="1920" height="1080" loading="lazy" decoding="async" alt="A TFTD alien craft in rotated and tilted 3DIso: stairs and consoles surround an aquanaut marked by a yellow arrow."></a>
    <figcaption><b>Rotate and tilt the battlefield.</b> The inside of a TFTD craft from a free camera angle. These battlefield views use Display resolution (1920×1080); click an image to open it full size.</figcaption>
  </figure>
</div>
<h3>Turn it on</h3>
<ol class="quick">
  <li>Open <b>Options &rarr; 3D VIEW &rarr; Advanced &rarr; Experimental</b> and set <b>3DIso</b> to <b>YES</b>. Its default is NO.</li>
  <li>Choose <b>3DIso art</b>: <b>3D</b> is the default; <b>Original</b> starts new battles with the classic map art.</li>
  <li>Choose <b>3DIso resolution</b>: <b>2x</b> is the default. <b>3x</b>, <b>4x</b> and <b>Display</b> give finer detail and take more rendering work. This is separate from the first-person <i>3D resolution</i> setting (under Screen), which has 2x, 3x and 4x too.</li>
  <li>Leave <b>3DIso 3D effects</b> on for the enhanced cursor, paths, shots, smoke, fire and enabled markers. Start a battle or return to the tactical map.</li>
</ol>
<p>Renderer <b>GPU</b> is useful at Display resolution. If movement of the camera is slow, try Battlescape resolution or reduce graphics effects. Turning and zooming the camera do not move a soldier or spend time units.</p>
<h3>Camera controls</h3>
<div class="tablewrap"><table class="grid keys"><thead><tr><th>Control</th><th>Action</th></tr></thead><tbody>
  <tr><td class="k"><kbd>F8</kbd> / <kbd>V</kbd></td><td>Switch between 3DIso and the selected soldier's first-person view. The return keeps the tactical camera's pose.</td></tr>
  <tr><td class="k"><kbd>F11</kbd> / axis button</td><td>At the original angle and size: switch 3D and original art for this battle. From a turned, tilted, zoomed or free-camera view: return to the original angle, tilt and zoom, keeping the chosen art. Press again there to switch art.</td></tr>
  <tr><td class="k">Curved-arrow buttons</td><td>Rotate the view a quarter turn, on from whatever angle it has.</td></tr>
  <tr><td class="k"><b>FREE</b></td><td>Enable the free camera. Turning it off keeps its angle, tilt and zoom; the curved arrows turn on from that angle. Right-click FREE to return to the original angle, tilt and zoom.</td></tr>
  <tr><td class="k">Right drag, with FREE</td><td>Turn and tilt the view.</td></tr>
  <tr><td class="k">Middle drag, with FREE</td><td>Move the camera across the battlefield.</td></tr>
  <tr><td class="k"><kbd>Ctrl</kbd> + wheel</td><td>With FREE off, Ctrl + wheel zooms at the pointer and the wheel alone changes floors. With FREE on, the wheel zooms and Ctrl + wheel changes floors.</td></tr>
  <tr><td class="k"><kbd>Ctrl</kbd> + right-drag</td><td>Rotate without FREE. Ctrl + middle-drag pans.</td></tr>
</tbody></table></div>
<p><b>F11 is the only 3DIso-specific key assigned by default.</b> In Controls you can bind <i>3DIso or map</i>, effects, zoom, turn, tilt, reset and free camera. Holding Shift with a bound turn key tilts instead: left makes the view flatter, right steeper. The map/3DIso binding switches the tactical renderer; F8 and V switch into first person.</p>
<!-- 3diso:hud-tour -->
<h3>Original art, 3D art and the cursor</h3>
<p><b>3DIso art sets the starting choice for new battles.</b> F11 and the axis button affect only the current battle. Opening options or changing resolution during that battle keeps its current art choice.</p>
<p>Original art is available at the original camera angle. When you rotate or tilt, the view uses the 3D representation; resetting restores the art you chose. With 3D art the selection cursor uses fine lines at the view's resolution at every angle, including the original one. With original art at the original angle, it keeps the classic pixel cursor.</p>
<div class="shots iso-shots">
  <figure>
    <a href="img/guide/3diso-original-art-tftd.png"><img src="img/guide/3diso-original-art-tftd.png" width="1920" height="1080" loading="lazy" decoding="async" alt="The same TFTD craft at the original isometric angle, using the classic pixel artwork for its walls, stairs and consoles."></a>
    <figcaption><b>Original art.</b> The classic pixel artwork at the original camera angle.</figcaption>
  </figure>
  <figure>
    <a href="img/guide/3diso-3d-art-tftd.png"><img src="img/guide/3diso-3d-art-tftd.png" width="1920" height="1080" loading="lazy" decoding="async" alt="The same TFTD craft and camera angle rendered with 3D art, showing depth in the consoles and stairs and a fine selection outline around the aquanaut."></a>
    <figcaption><b>3D art, same angle.</b> The scene gains depth and the selection outline uses the view's finer resolution. F11 switches between these art choices at this angle.</figcaption>
  </figure>
</div>
<p>Explored tiles and walkable floors keep the full red box. Only unexplored, unwalkable tiles and the space beyond the map show its three-line upper corner. To keep the full box everywhere, turn off <b>3DIso empty space cursor</b> under 3D View → Advanced → Experimental.</p>
<p>Hovering a visible friendly unit gives a gentle 1.5-second pulse. Healthy units use friendly green, wounded units use the HUD's wound colour, and units close to passing out use its stun warning colour. Passing out takes priority when both apply. UFO, TFTD and mods use their own palettes. Aiming, throwing, psi and waypoint cursors keep their action symbols.</p>
<p>The <b>Hitboxes</b> setting is separate from that selection cursor. Off, Aimed at, Blink and Always work at every rotation and in both art styles, even with 3DIso 3D effects off. In Aimed at mode, moving the pointer onto the HUD clears the highlight.</p>
<h3>Effects, feedback and camera transitions</h3>
<ul>
  <li><b>3DIso 3D effects</b> is on by default. It brings in the enabled 3D effects and markers; their individual settings still apply.</li>
  <li><b>Voxel units</b> work in both art styles and at every rotation, with 3DIso 3D effects enabled. The first model build can take a few seconds.</li>
  <li><b>Damage numbers</b> appear above visible units at every rotation when enabled. Enemy and wounded markers keep their relative screen size at Battlescape and Display resolution.</li>
  <li><b>Obliteration</b> works in 3DIso with its effects and Particles enabled. The game's overkill rules still decide which deaths leave no corpse.</li>
  <li><b>Hit, kill and swing sounds</b> enables the extra combat confirmation sounds. Ordinary weapon sounds and alien death cries remain the game's own sounds.</li>
  <li><b>3DIso flight</b>: Quick (default, 0.7 seconds), Smooth (1.5 seconds), or Off for an immediate cut. Press the view switch during a flight to reverse it. Both resolution modes are supported.</li>
  <li><b>3DIso smooth jumps</b> lets the camera glide between units and events. Leave it off to see the action immediately, especially during fast enemy turns.</li>
  <li><b>3DIso shot camera</b> adds optional zoom. The separate <a href="#projectile-camera">Projectile camera</a> setting controls tracking in both map views.</li>
  <li><b>3DIso weather</b> (off by default) adds rain, snow, sand and underwater particles, with 3DIso 3D effects enabled and Particles set to All.</li>
</ul>
<h3>Playing in 3DIso</h3>
<p>Click movement and shots use OXCE's battle rules and animation speeds. The first-person <i>Walking speed</i> setting controls walking through a soldier's eyes; use the game's Battlescape speed options for normal map movement and shots.</p>
<p>The Doom cheats work here too. Insert toggles the enabled cheats; IDKFA supplies ammunition, IDDQD makes soldiers invincible and their stat bars silver (darker steel in TFTD), and IDCLIP lets a clicked move pass straight through terrain. IDCLIP still needs an on-map destination free of other units.</p>
<p>Underwater in TFTD, deeper missions have their depth-specific atmosphere. The Jet Harpoon fires a small bubble burst and the Gas Cannon a much denser gas cloud; the Dart Pistol keeps its existing effect. These muzzle effects require Muzzle flashes, Particles and 3DIso 3D effects.</p>
</div>
</div></section>'''

STYLES = '''<section id="styles" class="sec gutter"><div class="col">
<h2>Two ways to play</h2>
<p class="intro">One setting decides how shots work: <i>FPS-style shooting (easier)</i>. Everything else (time units, energy, damage, line of sight, reaction fire, the aliens' minds) is the original game's either way.</p>
<div class="two">
  <div class="card">
    <h3>The game's own targeting <span class="tag">the default</span></h3>
    <ul>
      <li>The game's own accuracy roll; the hit chance shows by the crosshair, as the map's cursor shows it.</li>
      <li>Shots go for the exact point under the crosshair (or its tile, with <i>Aim at exact point</i> off), from the game's own muzzle points; "No line of fire" where the game says so (the laser shows it dimmed first).</li>
      <li>The accuracy line: how far a successful roll strays.</li>
      <li>Snap, aimed and auto as in the game.</li>
      <li>What you can do from a tile in 3D is what you can do on the map: switching with F8 never changes a shot.</li>
    </ul>
  </div>
  <div class="card">
    <h3>FPS style <span class="tag">FPS-style shooting on</span></h3>
    <ul>
      <li>No dice: rounds fly along the crosshair with a spread (firing skill and kneeling tighten it), recoil lifts your aim, the bloom grows as you fire.</li>
      <li>Each round leaves from your eye, so what you see past a corner, you can hit; and hits whatever is in the way.</li>
      <li>Snap = one round from the hip, aimed = one tight round, auto = a burst, hold the trigger for more.</li>
      <li>Rounds fly at a bullet's pace.</li>
      <li>Your skill decides more, the soldier's less: relaxed, and a different game.</li>
    </ul>
  </div>
</div>
<h3>Settings that bend the rules a little</h3>
<p>Each a setting, so you choose: <i>Jump over low obstacles</i> (vault a fence for 30 TU), <i>Fall damage</i> (injuries from drops), <i>Lean shots</i> and <i>Lean</i> (shoot from the side of your tile), <i>Akimbo</i>, <i>Melee hits walls and downed</i>, <i>Obliteration</i> (no corpse from a unit hit far past its health), <i>Force blocked shots</i> (as Ctrl on the map; an arcing shot the game would refuse always fires, as with Ctrl), <i>Turning costs TU</i> off (free turns), and the Doom cheats. Read each setting's description for its effect on the battle.</p>
</div></section>'''

def size_in(folder, name):
    """A picture's width and height in a folder of pages/ (1280x800 for one not there yet)."""
    path = os.path.join(ROOT, 'pages', folder, name)
    try:
        # Keep the correct aspect ratios when rebuilding the PNG gallery without Pillow.
        with open(path, 'rb') as image:
            header = image.read(24)
        if len(header) == 24 and header.startswith(b'\x89PNG\r\n\x1a\n') and header[12:16] == b'IHDR':
            return int.from_bytes(header[16:20], 'big'), int.from_bytes(header[20:24], 'big')
        from PIL import Image
        with Image.open(path) as image:
            return image.size
    except (ImportError, OSError):
        return 1280, 800


def size(name):
    return size_in(IMG, name)


def iso_hud_tour():
    """Number the real gameplay screenshot with HTML pins, keeping its pixels untouched."""
    out = ['''<h3 id="3diso-screen">The 3DIso screen, button by button</h3>
<p>Click a gold circle in this TFTD battle to identify a control, or open the <a href="#iso-toolbar">illustrated top bar</a>. In UFO and mods the buttons may look different.</p>
<figure class="tour iso-hud-tour">
<div class="iso-hud-scroll"><div class="iso-hud-frame"><div class="marks">
<a href="img/guide/readiness-3diso.png" aria-label="Open the unmarked 3DIso screenshot at full resolution"><img src="img/guide/readiness-3diso.png" width="1280" height="800" loading="lazy" decoding="async" alt="A full 3DIso TFTD battle: the 3D, inventory, axis, FREE, rotation and squad buttons across the top, compass at upper right, and the classic weapons, movement, turn and soldier-stat controls along the bottom."></a>
<svg class="iso-hud-pointers" viewBox="0 0 1280 800" aria-hidden="true" focusable="false">''']
    for _, pins, _, _ in ISO_HUD_MARKS:
        for x, y, to_x, to_y in pins:
            out.append('<line x1="%d" y1="%d" x2="%d" y2="%d" />' % (x, y, to_x, to_y))
    out.append('</svg>')
    for n, pins, title, _ in ISO_HUD_MARKS:
        for x, y, _, _ in pins:
            out.append('<a class="mark" href="#3diso-control-%d" style="left:%.3f%%;top:%.3f%%" aria-label="%s">%d</a>' %
                       (n, x / 1280 * 100, y / 800 * 100, escape('%d: %s' % (n, title), quote=True), n))
    out.append('''</div></div></div>
<figcaption>Pairs in the bottom toolbar are described upper button first, lower button second. On a narrow screen, scroll the picture sideways; click the picture for the unmarked full-size capture.</figcaption>
</figure><ol class="legend iso-hud-legend">''')
    for n, _, title, text in ISO_HUD_MARKS:
        out.append('<li id="3diso-control-%d"><b>%s.</b> %s</li>' % (n, escape(title), text))
    out.append('</ol><p>Enemy-sighting buttons and special actions appear when relevant; none are shown in this capture.</p>')
    return '\n'.join(out)


RELEASE_121 = """<section id="release-121" class="sec gutter"><div class="col">
<h2>1.21 · Through the sights</h2>
<p>Face a gun emplacement in first person or look through a squadmate’s camera. Eight views show which way the barrels point. X-Piratez Imps keep both legs and the vent blades turn inside a fixed housing. Smoke in 3DIso takes less work to draw.</p>
<p>Hover over the badges in the armour list. A silver shield marks normal armour. In X-Piratez, a blue helmet means sea gear and a yellow shield warns of a replacement. The white wing indicates flight or floating.</p>
<p>On Steam Deck, press <b>F7</b> twice in battle. If it shows <b>CPU</b>, lowering Render scale has no effect. Set <b>Options → 3D VIEW → Settings → Renderer</b> to <b>GPU</b>, confirm with <b>OK</b> and restart from the same shortcut. Look for <b>GPU DIRECT</b>.</p>
<p><a href="https://github.com/b0realis/OpenXcom3D/releases/tag/v1.21">Downloads and full release notes</a> · <a href="#handheld">Steam Deck controls</a> · <a href="#speed">Reading F7</a></p>
</div></section>"""

RELEASE_120 = """<section id="release-120" class="sec gutter"><div class="col">
<h2>1.20 · Into the swarm</h2>
<figure><a href="img/gallery/into-the-swarm.png"><img src="img/gallery/into-the-swarm.png" width="2566" height="1606" loading="lazy" alt="Swarmids in The X-Com Files, divers among the ruins in TWoTS, Locusts on a TWoTS street and a chain reaction in X-Piratez’s Chem Town"></a>
<figcaption>Top row — Swarmids in The X-Com Files and a dive among the ruins in TWoTS. Bottom row — Locusts on a TWoTS street and a chain reaction in X-Piratez’s Chem Town.</figcaption></figure>
<p>Turn on <b>Voxel units</b> to see TWoTS Locusts and X-Com Files Swarmids in flight. Rotate 3DIso to see the gaps between insects. The kill feed shows translated civilian and allied unit types. In 3DIso the camera now jumps straight to events by default. Enable <b>3DIso smooth jumps</b> to bring the glide back.</p>
<p>Before you fire a rocket, <a href="#blast-preview">check the blast radius</a>. A yellow triangle warns that you are in danger. The blue <a href="#friendlies">Friendly fire?</a> warning flags a squadmate. Neither prevents the shot.</p>
<p>In first person press <kbd>C</kbd> or the middle mouse button to release the cursor. A blue reminder appears above the crosshair. Press <kbd>C</kbd> again for mouse look or <kbd>F8</kbd> for the map.</p>
<p>Chain reactions run more smoothly in first person and 3DIso. On Steam Deck, try the tanks in X-Piratez’s Chem Town at 1280 × 800 with <b>Instant chain explosions</b> off. Press <kbd>F7</kbd> twice to compare average frame time with MAX below the minimap or camera window. For reports, include the <a href="#trouble">two-character build code</a> beside 1.20 on the main menu.</p>
<p class="intro">Lost in a base? Open the corner map to retrace your steps. To watch the squad and a soldier’s camera together, try the optional <a href="#command-feed">live command feed</a>. <a href="https://github.com/b0realis/OpenXcom3D/releases/tag/v1.20">Downloads and release notes</a></p>

<h3 id="corner-map">First-person minimap</h3>
<p>Press <kbd>Shift</kbd>+<kbd>M</kbd> in first person to show or hide the corner map. It starts off. <kbd>M</kbd> opens the full tactical map.</p>
<p>Choose <b>Options → 3D View → Advanced → View and Camera → Minimap style</b>. New profiles use <b>Isometric</b> with a fixed orientation. An upgrade keeps your saved choice.</p>
<div class="shots map-styles">
<figure><a href="img/guide/minimap-isometric.png"><img src="img/guide/minimap-isometric.png" width="396" height="320" loading="lazy" alt="Isometric view of a base corridor with raised walls and a cyan lift to the right of the soldier"></a>
<figcaption><b>Isometric · default</b> Raised walls show the corners. With Fixed selected, north points to the upper right.</figcaption></figure>
<figure><a href="img/guide/minimap-top-down.png"><img src="img/guide/minimap-top-down.png" width="396" height="320" loading="lazy" alt="Top down view of the same corridor with the cyan lift above and to the right of the soldier"></a>
<figcaption><b>Top down</b> A flat floor plan makes it easy to count tiles. Choose North up to keep north at the top.</figcaption></figure>
</div>
<p>The yellow arrow is your soldier. The shaded cone shows where you’re looking. Orange marks closed doors and cyan marks stairs and lifts. Green dots are teammates. Red enemy dots disappear when the squad loses sight of them.</p>
<ul class="quick">
<li><b>Look ahead.</b> In either style, set <b>Minimap orientation</b> to <b>View up</b>. The map turns with you and keeps your soldier two-thirds of the way down the window.</li>
<li><b>See more ground.</b> Press <kbd>C</kbd> to free the cursor, then scroll over the map. With <b>Minimap range</b> on Auto, Small shows 15 tiles across, Medium 22 and Large 30. Choose a fixed range to enlarge the symbols without changing the area shown.</li>
<li><b>On Steam Deck</b>, hold <b>L4</b> for the corner map or tap it for the full map. With the command wheel open, use <b>L1</b> and <b>R1</b> to resize the inset. Press <b>B</b> to close the wheel.</li>
<li><b>Find your way back.</b> The fading trail remembers up to 18 steps on this floor, even if you just opened the map. Changing floors starts a new trail.</li>
</ul>
<h3 id="minimap-alerts">Reading the alerts</h3>
<p>A flash on the rim points towards an incoming hit. Near misses give a fainter, shorter flash. The <a href="#corner-map">two maps above</a> show example bearings from the same position.</p>
<div class="tablewrap"><table class="grid"><thead><tr><th scope="col">Signal</th><th scope="col">What it means</th></tr></thead><tbody>
<tr><th scope="row">Pink ↑</th><td>The attack came from above.</td></tr>
<tr><th scope="row">Dark red ↓</th><td>The attack came from below.</td></tr>
<tr><th scope="row">Red</th><td>The attack came from your level or its height is unknown.</td></tr>
<tr><th scope="row">Pulsing grenade</th><td>The squad can see a thrown or armed grenade on your floor.</td></tr>
</tbody></table></div>
<p>With <b>Minimap alerts</b> on, the inset stays with the soldier’s camera during enemy turns in 3D. You can turn the alerts and the trail off separately under <b>View and Camera</b>.</p>

<h3 id="command-feed">Live command feed</h3>
<p>For testing, turn on <b>Options → 3D View → Advanced → Cheats → Live command feed (debug)</b>. This replaces the usual isometric screen. Turn it off to return to the normal map. The first-person minimap works independently.</p>
<div class="shots iso-shots"><figure class="wide">
<a href="img/guide/command-feed-tftd.png"><img src="img/guide/command-feed-tftd.png" width="1280" height="800" loading="lazy" decoding="async" alt="Underwater command feed with the squad at upper left, the soldier’s view at upper right, a 50% isometric drone at lower left and the tactical map at lower right"></a>
<figcaption>The upper-right panel shows the sunken ruins through Olivia King’s eyes. Below, compare the drone’s view of the squad on the left with the tactical map on the right. Open the picture for full size.</figcaption>
</figure></div>
<ul class="quick">
<li><b>Follow a soldier.</b> The bottom-left window starts in camera mode with <b>FOLLOW</b> on. Select another soldier to follow them. Use a pan arrow to release the drone, then press <b>FOLLOW</b> to reattach it.</li>
<li><b>Enlarge a window.</b> Click the square in the title bar. Click it again to restore the drone or the selected <b>Squad</b>, <b>Inventory</b> or <b>Hit Log</b> tab. The top bar’s <b>INV</b> opens the full inventory. Return from first person with <b>FEED</b> and from the tactical map with <b>OK</b>.</li>
<li><b>Change the drone view.</b> Select <b>ISO</b> for the colour map shown above, then press <b>3D</b> to cycle through 75%, 50% and the classic map. At either 3D size the arrows rotate 90° and the diamond resets the angle.</li>
<li><b>Move the camera.</b> Maximise the 3DIso drone with the square in its title bar to reveal <b>FREE</b>. Right-drag to turn and tilt, middle-drag to pan and scroll to zoom. Hold <kbd>Ctrl</kbd> while scrolling to change levels. Shrinking the drone window turns FREE off.</li>
<li><b>Check the weapon.</b> Press <b>HUD</b> in the soldier’s camera or the enlarged camera drone to toggle the strip showing the active hand, item, ammo, action and TU cost. In <b>ISO</b>, the drone’s <b>HUD</b> button opens the classic toolbar instead.</li>
<li><b>Adjust performance.</b> <b>Sharp command feed</b> draws the drone at display resolution where supported. Switch it off under <b>Cheats</b> to reduce rendering work at the same zoom.</li>
</ul>

<h3>More in 1.20</h3>
<p>Press <kbd>Esc</kbd> to pause during the enemy turn. If a soldier card is open, the kill feed moves below it. Gold Zs mark a knockout. At night, light fades gradually across the shoreline.</p>
<p>Compare <a href="#models">sprites and voxel units</a>, see <a href="#vehicle-views">how vehicles turn</a> or try the <a href="#wheel">command wheel</a>. Watch the crosshair for <a href="#friendlies">Friendly fire?</a> or a yellow triangle if you are in the blast.</p>
<p><a href="#preferences">Preview recommended settings</a>, check <a href="#speed">frame time with F7</a> or set up <a href="#handheld">Steam Deck controls</a>.</p>
<p>For <a href="#x-files">The X-Com Files</a>, <a href="#piratez">X-Piratez</a> and <a href="#twots">The World of (Terrifying) Silence</a>, see the campaign guides. Our <a href="https://github.com/b0realis/OpenXcom3D/blob/main/docs/mods/README.md">battle gallery and setup notes</a> also cover Final Mod Pack, 40k, ROSIGMA, UNEXCOM, Bureau 11, Area 51 and Community Map Pack. UNEXCOM 1.5.2 needs a small Ufopaedia fix. Bureau 11 runs independently and has a few asset errors. Community Map Pack needs maps and routes from TFTD.</p>
</div></section>"""


RELEASE_119 = """<section id="release-119" class="sec gutter"><div class="col">
<h2 id="experimental-6">1.19 — polish &amp; couch</h2>
<p class="intro">Find your way back with the corner map, give orders from the couch and keep the view steady through a burst. <a href="https://github.com/b0realis/OpenXcom3D/releases/tag/v1.19">Download 1.19</a> or read <a href="https://github.com/b0realis/OpenXcom3D/blob/main/docs/releases/v1.19.md">all changes since 1.18</a>.</p>
<div class="shots iso-shots"><figure class="wide">
<a href="img/gallery/polish-and-couch.png"><img src="img/gallery/polish-and-couch.png" width="2566" height="1606" loading="lazy" decoding="async" alt="Underwater explosions at a plane wreck, the Triton in 3DIso, the Steam Deck command wheel and two Chryssalids charging in first person"></a>
<figcaption>The top row shows a chain of explosions at a plane wreck in Terror from the Deep and the Triton in 3DIso. Below the wreck, the Steam Deck command wheel opens beside the minimap. At bottom right, two Chryssalids charge in X-Piratez. Select the picture for full size.</figcaption>
</figure></div>
<h3>Faster views and map controls</h3>
<ul>
<li class="row"><b>First person and 3DIso</b> reuse lighting and update changed tiles. The GPU spends less time on smoke, light shafts and reflections. Large maps can keep more UFOs on the GPU. The first launch after an upgrade may use software rendering while shaders compile.</li>
<li class="row"><b>Steam Deck</b> starts at 100% render scale. The launcher selects 1280×800 handheld or 1920×1080 on a Full HD primary display. Use <code>--handheld</code> or <code>--1080p</code> to override detection. The profile targets 60 FPS. Busy scenes can run slower.</li>
<li class="row"><b>3DIso with FREE off</b> lets you rotate with Ctrl + right-drag and pan with Ctrl + middle-drag. A click without dragging keeps the usual map action.</li>
<li class="row"><b>HUD icon style</b> lets you keep the artwork for each view with Respective, or choose OXCE or 3D everywhere. The selected soldier’s arrow follows during walking and scrolling.</li>
</ul>
<h3 id="projectile-camera">A steadier camera during bursts</h3>
<p>In <b>Options → Advanced → OXC → Battlescape</b>, choose <b>Projectile camera</b>. You can also search for it in Advanced. This controls both classic ISO and 3DIso.</p>
<div class="tablewrap"><table class="grid"><thead><tr><th>Mode</th><th>What happens when you fire</th></tr></thead><tbody>
<tr class="row"><th>Smart (default)</th><td>Keep the view still while the shot fits. Follow a single shot if it leaves the screen. Hold the target during bursts, including minigun fire. Show off-screen explosions and the final impact. Return once unless you pan or change floors.</td></tr>
<tr class="row"><th>Fixed</th><td>Keep your view through shots and impacts. Choose this if automatic camera movement is uncomfortable.</td></tr>
<tr class="row"><th>Classic</th><td>Use the previous tracking. A long burst can move the camera between the shooter and the target repeatedly.</td></tr>
</tbody></table></div>
<p class="note"><b>For one burst</b>, hold <kbd>Alt</kbd> when you click to fire. You can let go while the soldier turns. <kbd>Shift</kbd> still gives exact aim in 3DIso. <kbd>Ctrl</kbd>+<kbd>Shift</kbd> still works for spray.</p>
<p>The optional <b>3DIso shot camera</b> under <b>3D View → Advanced → Experimental</b> adds zoom. Smart zooms once per burst and keeps the target steady between rounds. Fixed and Alt suppress the zoom. First-person aiming and screen shake have separate controls.</p>
<h3>Finding your way in first person</h3>
<p>Press <kbd>Shift</kbd>+<kbd>M</kbd> to toggle the corner minimap. In 1.19 the default style is Top down. Choose Isometric under <b>Options → 3D View → Advanced → View and Camera → Minimap style</b>. Both styles show your last 18 steps on this floor.</p>
<p><a href="#corner-map">Compare the two styles</a> and see the new ranges and <a href="#minimap-alerts">alerts in 1.20</a>.</p>
<h3>Movement and readiness</h3>
<ul>
<li class="row"><b>Preview a walk.</b> Click once in either ISO view to see remaining time units above energy. The colours match the classic map. A red step costs more time units or energy than you have. A reachable step can leave exactly zero. Click the same tile again to walk. New profiles and Recommended game options enable both numbers and leave arrows off. Change any of the three under <b>Options → Battlescape → Path Preview</b>.</li>
<li class="row"><b>Check your range.</b> Hold <kbd>&#39;</kbd> (apostrophe) in 3DIso or toggle <b>TU</b> on the tactical map. Solid green preserves your reserve. Dashed amber spends it. A red cross marks an unreachable tile.</li>
<li class="row"><b>Open the UFOPaedia.</b> Press <kbd>U</kbd> in either ISO view or in first person. Profiles with the old U conflict move walking range to apostrophe. If that key is taken, choose a free one under <b>Options → 3D View → Controls → 3DIso: movement range</b>.</li>
<li class="row"><b>Read the squad bar.</b> Turn on <b>Options → 3D View → Settings → Soldier readiness</b> to see remaining TU, reserves, done marks and warnings for empty ammunition, wounds and fire. Hold <kbd>Alt</kbd> to see visible units’ facing at any 3DIso rotation.</li>
<li class="row"><b>Scroll settings.</b> Click an arrow for one row, hold it to repeat or right-click to jump to that end.</li>
</ul>
<h3 id="deck-controls">Steam Deck controls</h3>
<p>In 1.19 the launcher sets both map scales on each start. In <a href="#release-120">1.20</a> the first launch sets 2× handheld or 3× on a Full HD display. Later launches keep your saved Geoscape and Battlescape scales.</p>
<p>Run <code>play-deck.sh</code> once and apply <b>OpenXcom3D - Deck</b> in the Steam shortcut’s <i>Controller settings → Templates</i>. Leave <b>Controller support</b> on and <b>Controller layout</b> on Auto. The launcher updates factory templates and preserves custom ones. If L5 still releases the cursor, save your custom bindings and reapply the new template.</p>
<div class="tablewrap"><table class="grid"><thead><tr><th>Control</th><th>Map and first person</th></tr></thead><tbody>
<tr class="row"><th>Menu (right) / View (left)</th><td>Menu switches between the selected soldier’s eyes and the map. Tap View for Escape or the game menu. Hold View for the wheel with the right stick and A.</td></tr>
<tr class="row"><th>Left stick / L3</th><td>Flick left or right for a quarter turn in 3DIso, up or down for a floor. Recenter between steps. Click to toggle FREE and pan continuously. In first person the stick walks and strafes.</td></tr>
<tr class="row"><th>Right stick / R3</th><td>Point and scroll at map edges. In FREE, rotate and tilt. Click to reset 3DIso. In first person click to release the cursor or resume looking.</td></tr>
<tr class="row"><th>Right pad</th><td>Point and click in menus and on the map. Move to an edge to scroll. Look around in first person. Older profiles can enable <b>Options → Battlescape → Edge Scroll → Auto</b>.</td></tr>
<tr class="row"><th>Left pad</th><td>Touch to open the command wheel. Slide to highlight a command. Lift your finger to rest. Click or press A to confirm. Click the center or press B to cancel. In 1.20 the <a href="#wheel">command wheel</a> explains dimmed choices and shows shot costs. Shift+Q opens it with the mouse.</td></tr>
<tr class="row"><th>L4 / R4</th><td>Tap L4 for the full map or hold it for the first-person inset. With the wheel open, L1 and R1 resize the inset. R4 toggles the flashlight.</td></tr>
<tr class="row"><th>L5 / R5</th><td>L5 toggles night vision. R5 opens hit history.</td></tr>
</tbody></table></div>
<p>Press A, B, Menu or a trigger to skip the intro. Each view shows <b>Deck button hints</b> once per battle after controller input. Turn them off under <b>3D View → Settings</b>.</p>
<p class="note"><b>R2 double-clicks in inventory?</b> In Steam Input, choose <b>Edit Layout → Triggers → R2 → Simple Threshold</b> and switch off <b>Hold to Repeat (Turbo)</b>. You control this binding in Steam.</p>
<h3>Battlefield fixes and effects</h3>
<ul>
<li class="row"><b>Footing and falls.</b> Units keep their footing at the original 3DIso angle, on sunken sand and in rice paddies. When a floor gives way, bodies and unconscious units fall. A flying unit killed by reaction fire on its own turn falls without turning first.</li>
<li class="row"><b>Equipment.</b> Built-in scanners such as the attack dog’s in The X-Com Files open the normal scanner for your view at the mod’s TU cost. Scope zoom now follows the counter at a steady rate.</li>
<li class="row"><b>Aftermath.</b> Traces of unseen kills appear when the area comes into view. Large pools keep their size up close. Sectopods leave sparks and mechanical debris. With Gore on, burning deaths leave charred bodies on the ground and in inventory.</li>
<li class="row"><b>Pausing</b> keeps the scene behind the menu on direct GPU displays. A frozen first-person feed holds its last frame until the signal cuts out.</li>
<li class="row"><b>Units and floors.</b> Hovering units such as X-Piratez Academy Drones fit below low ceilings in sprite and voxel views, including the camera preview. Hitbox outlines clear the floor. Aiming and collision are unchanged.</li>
<li class="row"><b>Alien craft.</b> The Terror Ship’s north hull is solid opposite the double doors. Its upper-deck mirrored panels follow Liquid screens in first person when Reflections is on. The X-Piratez Large Scout door keeps its panel colour. The ceiling under the battleship command deck matches the hull locally, preserving other ceilings and floor art.</li>
<li class="row"><b>Metallic surfaces</b> gives the hull a smooth sheen without isolated speckles. Reflections remain a separate option.</li>
<li class="row"><b>Impacts.</b> Walls and closed doors block spray and stains from heavy hits and obliterations. Open or destroyed doors let them through. With Gore and Particles on, plasma, laser, electrical and chemical hits can leave a puff of smoke on soft obliterations and hits costing at least 70 HP, including on machines.</li>
<li class="row"><b>Special effects.</b> With Gore on, Celatid acid leaves stains and Deep One attacks produce sparks and charring. With particles enabled, a Celatid overkill dissolves the victim, even in first person. X-Piratez Celatid Spit and the Aquaman Discharger have matching effects. Acid Spit, Strong Acid Spit, Strix Acid Breath and Acid Maw also support the dissolve. Damage, loot and recovery rules stay the same.</li>
</ul>
</div></section>"""


def sections():
    """The guide's sections, as HTML, for between the page's guide markers."""
    out = []
    w = out.append
    w('<div class="guide">')
    # start
    w('''<section id="start" class="sec gutter"><div class="col">
<h2>Start here</h2>
<ol class="quick">
  <li>In a battle press <kbd>F8</kbd> (or <kbd>V</kbd>): you're in your soldier's eyes. The same key goes back to the map, any time.</li>
  <li>Look with the mouse, walk with <kbd>W</kbd><kbd>A</kbd><kbd>S</kbd><kbd>D</kbd>: every tile costs its time units, as on the map.</li>
  <li>Click to fire at the crosshair; <kbd>Z</kbd> <kbd>X</kbd> pick snap or aimed, the mouse wheel cycles modes.</li>
  <li><kbd>C</kbd> frees the cursor to click the buttons; <kbd>H</kbd> brings the map's whole bottom HUD into 3D.</li>
  <li><kbd>Tab</kbd> goes to the next soldier, <kbd>Backspace</kbd> ends the turn.</li>
  <li><b>Esc &rarr; Options &rarr; 3D VIEW</b> has the settings and the keys, from the main menu or in a battle.</li>
</ol>
</div></section>''')
    w(RELEASE_121)
    w(RELEASE_120)
    w(RELEASE_119)
    w(STYLES)
    w(CONTROLLERS)
    w(ISO3D.replace('<!-- 3diso:hud-tour -->', iso_hud_tour()))
    # keys
    w('<section id="keys" class="sec gutter"><div class="col">\n<h2>Keys</h2>\n<p class="intro">These are the defaults. For a configurable 3D command, use <b>Options → 3D View → Controls</b>. Click its row, then press a key. Right-click clears the binding. The base game has its own Controls page. Shortcuts such as Shift+Q are fixed.</p>')
    for group, rows in KEYS:
        w('<h3>%s</h3>\n<div class="tablewrap"><table class="grid keys"><thead><tr><th>Key</th><th>What it does</th><th>How it plays</th></tr></thead><tbody>' % group)
        for keys, what, plays in rows:
            w('<tr class="row"><td class="k">%s</td><td>%s</td><td class="plays">%s</td></tr>' % (keys, what, plays))
        w('</tbody></table></div>')
    w('''<h3>The classic HUD in 3D</h3>
<p><kbd>H</kbd> shows the game's own bottom HUD over the 3D view with a free cursor; every button works. The map level buttons look 30&deg; up or down, the centre button turns the view back to the way the soldier faces, the red enemy buttons turn the view to that enemy (right click: switch to the soldier who sees it), and a shot picked from a hand's menu becomes the fire mode.</p>
<h3>On the Steam Deck</h3>
<p>See <a href="#deck-controls">Steam Deck controls</a> for the wheel, rear buttons and shortcuts for both maps.</p>
</div></section>''')
    # screen
    w('<section id="screen" class="sec gutter"><div class="col">\n<h2>On screen</h2>\n<p class="intro">The 3D view\'s heads-up display, its icons and its messages.</p>')
    w('<figure class="tour"><div class="marks"><img src="%shud.png" width="1280" height="800" loading="lazy" alt="The 3D view with its heads-up display: the top bar, the compass, the crosshair with its shot info, the soldier\'s panel and the weapon in hand.">' % IMG)
    for n, x, y, title, _ in HUD_MARKS:
        w('<span class="mark" style="left:%d%%;top:%d%%" aria-hidden="true">%d</span>' % (x, y, n))
    w('</div><figcaption>The heads-up display, numbered below.</figcaption></figure>\n<ol class="legend">')
    for n, x, y, title, text in HUD_MARKS:
        w('<li class="row"><b>%s.</b> %s</li>' % (title, text))
    w('</ol>\n<h3>The crosshair: one shape per fire mode, and its marks</h3>\n<figure class="strip"><img src="%scrosshairs_111.png" width="%d" height="%d" loading="lazy" alt="The crosshair\'s shapes, one per fire mode: snap, aimed, auto, throw, launch, melee, psi, use; the ticks of a hit and a kill; a blue shield for no harm and a green door for a door."></figure>\n<ul class="chips">' % ((IMG,) + size('crosshairs_111.png')))
    for name, shape in CROSSHAIRS:
        w('<li><b>%s</b> %s</li>' % (name, shape))
    w('</ul>\n<h3>Signs and messages</h3>\n<div class="tablewrap"><table class="grid"><tbody>')
    for name, text in SIGNS:
        w('<tr class="row"><th>%s</th><td>%s</td></tr>' % (name, text))
    w('</tbody></table></div>\n<figure class="pair"><img src="%strajectory.png" width="1280" height="800" loading="lazy" alt="The trajectory of a throw: a light cyan arc onto a diamond where it lands."><figcaption>The trajectory: a grenade\'s arc, and where it lands.</figcaption></figure>\n</div></section>' % IMG)
    # settings
    w('<section id="settings" class="sec gutter"><div class="col">\n<h2>3D View settings</h2>\n<p class="intro">Open <b>Options &rarr; 3D VIEW</b> from the main menu or during battle. <b>Settings</b> has 13 rows, including seven shortcuts marked below. <b>Controls</b> lets you change the keys. <b>Advanced</b> groups the detailed options by subject. Left-click to toggle or advance, right-click to go back. Defaults appear in bold. A preset can change several values at once. Browse the <a href="#menu-reference">illustrated menu</a> or jump to <a href="#option-index">settings A–Z</a>.</p>')
    for group, rows in SETTINGS:
        w('<h3>%s</h3>\n<div class="tablewrap"><table class="grid settings"><thead><tr><th>Setting</th><th>Choices</th><th>What it does</th><th>How it plays</th></tr></thead><tbody>' % group)
        for name, default, choices, what, plays in rows:
            shown = ' / '.join('<b>%s</b>' % c if c == default else c for c in choices.split(' / ')) if default in choices.split(' / ') else '%s <span class="def">(<b>%s</b>)</span>' % (choices, default)
            if name in SHORTCUTS:
                name += '<br><small>Also on Settings</small>'
            w('<tr class="row"><td class="s">%s</td><td class="c">%s</td><td>%s</td><td class="plays">%s</td></tr>' % (name, shown, what, plays))
        w('</tbody></table></div>')
    w('</div></section>')
    # features
    w('<section id="features" class="sec gutter"><div class="col">\n<h2>Features</h2>\n<p class="intro">What there is to do in 3D, how it plays, and what it looks like.</p>')
    for fid, title, pictures, keys, what, plays in FEATURES:
        w('<article class="feature row" id="f-%s"><h3>%s</h3>' % (fid, title))
        if pictures:
            # (two pictures to a row; a wide one, side by side halves, takes the whole row)
            w('<div class="shots">' + ''.join('<figure%s><a href="%s%s"><img src="%s%s" width="%d" height="%d" loading="lazy" alt="%s"></a><figcaption>%s</figcaption></figure>'
                % ((' class="wide"' if size(f)[0] > 2 * size(f)[1] else '', IMG, f, IMG, f) + size(f) + (c, c)) for f, c in pictures) + '</div>')
        w('<p>%s</p>' % what)
        if keys:
            w('<p class="meta"><span>Keys</span> %s</p>' % keys)
        if plays:
            w('<p class="meta"><span>How it plays</span> %s</p>' % plays)
        w('</article>')
    w('</div></section>')
    # the gallery
    w('<section id="gallery" class="sec gutter"><div class="col gallery">\n<h2>Gallery</h2>\n<p class="intro">From the field: the battles in pictures, from <i>UFO</i>, <i>Terror From The Deep</i>, XPiratez and X-Com Files. Click one for it at full size.</p>')
    for f, title, caption in GALLERY:
        width, height = size_in(GALLERY_IMG, f)
        w('<figure class="row"><a href="%s%s"><img src="%s%s" width="%d" height="%d" loading="lazy" alt="%s: %s"></a><figcaption><b>%s</b> %s</figcaption></figure>'
          % (GALLERY_IMG, f, GALLERY_IMG, f, width, height, title, caption, title, caption))
    w('</div></section>\n</div>')
    return '\n'.join(out)


def splice(text, begin, end, inner):
    """The text with what lies between two markers replaced."""
    a = text.index(begin) + len(begin)
    b = text.index(end, a)
    return text[:a] + '\n' + inner + '\n' + text[b:]


EXTRA_CSS = '''
/* ---------- the bar: sections and search (the system switch sits with the steps) ---------- */
.jump { display: flex; flex-wrap: wrap; gap: 0.3rem 0.9rem; font: 700 0.8rem/1.4 var(--font-mono); text-transform: uppercase; letter-spacing: 0.05em; }
.jump a { text-decoration: none; color: var(--accent); }
.jump a:hover { color: var(--gold); }
.find { display: flex; align-items: center; gap: 0.5rem; font: 700 0.8rem/1 var(--font-mono); text-transform: uppercase; letter-spacing: 0.05em; color: var(--muted); }
.find input {
  font: 0.92rem var(--font-body); padding: 0.45rem 0.6rem; border: 1px solid var(--edge); border-radius: 2px;
  background: var(--term-bg); color: var(--fg); width: 15rem; max-width: 60vw; box-shadow: inset 0 0 12px rgb(58 114 196 / 0.18);
}
.find input::placeholder { color: var(--term-dim); }
.ospanel {
  display: flex; flex-wrap: wrap; align-items: center; justify-content: space-between; gap: 0.6rem 1.5rem; margin: 0 0 1rem;
  background: var(--surface); border: 1px solid var(--edge); border-radius: 2px; padding: 0.65rem 0.9rem; box-shadow: var(--shadow);
}
.part { font-size: clamp(1.4rem, 3.5vw, 1.9rem); margin: 0 0 0.75rem; color: var(--gold); text-transform: uppercase; display: flex; align-items: center; gap: 0.75rem; }
/* ---------- the guide: each section's title an X-COM screen's, gold with a line ---------- */
.guide .col { max-width: 64rem; }
.sec .col { padding-block: 2.25rem 0.5rem; }
.sec h2, .part {
  display: flex; align-items: center; gap: 0.75rem; font-size: clamp(1.4rem, 3.5vw, 1.9rem); margin: 0 0 0.6rem;
  color: var(--gold); text-transform: uppercase; letter-spacing: 0.06em; text-shadow: 0 0 18px rgb(242 196 67 / 0.25);
}
.sec h2::before, .part::before { content: "//"; color: var(--edge); text-shadow: none; }
.sec h2::after, .part::after { content: ""; flex: 1; height: 2px; background: linear-gradient(90deg, var(--edge), transparent); }
.sec h3 { font: 700 0.95rem/1.3 var(--font-mono); text-transform: uppercase; letter-spacing: 0.06em; color: var(--cyan); margin: 1.8rem 0 0.6rem; }
.guide .intro { max-width: 46rem; color: var(--muted); margin: 0 0 1rem; }
.quick { display: grid; gap: 0.5rem; padding-left: 1.5rem; max-width: 46rem; }
.quick li::marker { color: var(--gold); font-family: var(--font-mono); font-weight: 700; }
.two { display: grid; grid-template-columns: minmax(0, 1fr) minmax(0, 1fr); gap: 1rem; }
.card { background: var(--surface); border: 1px solid var(--line); border-top: 3px solid var(--gold); border-radius: 2px; padding: 0.9rem 1.1rem; box-shadow: var(--shadow); }
.two .card:last-child { border-top-color: var(--cyan); }
.card h3 { margin-top: 0.2rem; color: var(--fg); font-size: 1rem; }
.card ul { padding-left: 1.1rem; margin: 0; display: grid; gap: 0.4rem; }
.card li::marker { color: var(--gold); }
.tag { font: 700 0.68rem/1 var(--font-mono); background: transparent; color: var(--gold); border: 1px solid var(--gold); padding: 0.2rem 0.4rem; border-radius: 2px; vertical-align: middle; letter-spacing: 0.06em; }
.two .card:last-child .tag { color: var(--cyan); border-color: var(--cyan); }
/* ---------- tables: X-COM panels ---------- */
.tablewrap { overflow-x: auto; border: 1px solid var(--edge); border-radius: 2px; background: var(--surface); box-shadow: var(--shadow); }
table.grid { border-collapse: collapse; width: 100%; font-size: 0.93rem; }
.grid th, .grid td { text-align: left; vertical-align: top; padding: 0.55rem 0.75rem; border-top: 1px solid var(--line); }
.grid thead th {
  border-top: 0; background: linear-gradient(#173159, #10233f); font: 700 0.74rem/1.3 var(--font-mono);
  text-transform: uppercase; letter-spacing: 0.08em; color: var(--gold); border-bottom: 1px solid var(--edge);
}
.grid tbody tr:hover { background: var(--raise); }
.grid tbody th { width: 13rem; color: var(--fg); }
.grid td.k { white-space: nowrap; width: 12rem; }
.grid td.s { font-weight: 700; width: 12rem; color: #f0f5ff; }
.grid td.c { width: 10rem; color: var(--muted); font: 0.84rem/1.5 var(--font-mono); }
.grid td.c b { color: var(--gold); }
.grid td.plays { color: var(--muted); width: 30%; }
.def { color: var(--muted); }
.guide kbd { margin: 0.08em 0.1em; }
/* ---------- pictures: helmet camera frames ---------- */
.guide figure { margin: 0 0 1rem; }
.guide figcaption { font-size: 0.85rem; color: var(--muted); margin-top: 0.45rem; }
.marks { position: relative; }
.marks img, .shots img, .strip img, .pair img, .gallery img {
  border: 2px solid var(--edge); border-radius: 2px; image-rendering: pixelated;
  box-shadow: 0 0 0 1px #02060d, 0 0 22px rgb(58 114 196 / 0.25), 0 12px 30px rgb(0 0 0 / 0.55);
}
.shots a:hover img, .gallery a:hover img { border-color: var(--gold); }
.pair { max-width: 40rem; }
.mark { position: absolute; transform: translate(-50%, -50%); width: 1.8rem; height: 1.8rem; border-radius: 50%; display: grid; place-items: center;
  background: radial-gradient(circle at 35% 30%, #ffe28a, var(--gold) 60%, #b98a17); color: var(--gold-ink); font: 700 0.95rem/1 var(--font-mono);
  box-shadow: 0 0 0 3px rgb(0 0 0 / 0.7), 0 0 14px rgb(242 196 67 / 0.6); }
.legend { display: grid; gap: 0.4rem; padding-left: 1.5rem; max-width: 52rem; }
.legend li::marker { color: var(--gold); font: 700 1em var(--font-mono); }
.legend b { color: #f0f5ff; }
.chips { display: flex; flex-wrap: wrap; gap: 0.4rem; list-style: none; padding: 0; margin: 0 0 1rem; }
.chips li { background: linear-gradient(#1d3b6b, #12284c); border: 1px solid #02060d; box-shadow: var(--bevel); border-radius: 2px; padding: 0.25rem 0.7rem; font-size: 0.88rem; }
.chips b { color: var(--gold); font-family: var(--font-mono); text-transform: uppercase; font-size: 0.85em; }
/* ---------- features: one panel each ---------- */
.feature { background: var(--surface); border: 1px solid var(--line); border-left: 3px solid var(--edge); border-radius: 2px; padding: 0.9rem 1.1rem 0.5rem; margin-top: 1rem; box-shadow: var(--shadow); }
.feature:hover { border-left-color: var(--gold); }
.feature h3 { margin-top: 0.1rem; }
.shots { display: grid; grid-template-columns: repeat(auto-fill, minmax(min(22rem, 100%), 1fr)); gap: 0.75rem; margin: 0.5rem 0 0.75rem; }
.shots figure.wide { grid-column: 1 / -1; }
.shots figure { margin: 0; }
.map-styles { max-width: 51rem; gap: 1rem; }
.map-styles figure { max-width: 25rem; }
.map-styles figcaption b { display: block; color: var(--gold); }
#release-121 p, #release-120 p { max-width: 49rem; }
.iso-shots img { image-rendering: auto; } /* Keep Display-resolution captures smooth when scaled down. */
.iso-hud-scroll { overflow-x: auto; }
.iso-hud-frame { min-width: 46rem; padding: 0.25rem 0.25rem 2.1rem; }
.iso-hud-tour img { width: 100%; image-rendering: auto; }
.iso-hud-pointers { position: absolute; inset: 0; width: 100%; height: 100%; overflow: visible; pointer-events: none; }
.iso-hud-pointers line { stroke: var(--gold); stroke-width: 2; vector-effect: non-scaling-stroke; }
.iso-hud-tour .mark { width: 1.35rem; height: 1.35rem; font-size: 0.72rem; text-decoration: none; box-shadow: 0 0 0 2px #02060d; }
.iso-hud-tour .mark:hover, .iso-hud-tour .mark:focus-visible { outline: 2px solid var(--cyan); outline-offset: 3px; }
.iso-hud-legend li { scroll-margin-top: 7rem; padding: 0.25rem; }
.iso-hud-legend li:target { background: var(--surface); outline: 1px solid var(--gold); }
.feature p { max-width: 50rem; margin: 0 0 0.6rem; }
.meta span { display: inline-block; min-width: 7.5rem; font: 700 0.74rem/1.3 var(--font-mono); text-transform: uppercase; letter-spacing: 0.08em; color: var(--cyan); }
/* ---------- the gallery ---------- */
.gallery figure { margin: 0 0 1.75rem; }
.gallery figcaption { display: flex; flex-wrap: wrap; gap: 0.25rem 0.75rem; align-items: baseline; margin-top: 0.55rem; }
.gallery figcaption b { font: 700 0.8rem/1.3 var(--font-mono); text-transform: uppercase; letter-spacing: 0.1em; color: var(--gold); }
.hidden { display: none !important; }
@media (max-width: 720px) {
  .two { grid-template-columns: minmax(0, 1fr); }
  /* the tables' rows as blocks: the key or setting, its choices, what it does, how it plays */
  .grid thead { display: none; }
  .grid, .grid tbody, .grid tr, .grid td, .grid tbody th { display: block; width: auto !important; white-space: normal; }
  .grid tr { border-top: 1px solid var(--line); padding: 0.55rem 0.8rem; }
  .grid tbody tr:first-child { border-top: 0; }
  .grid td, .grid tbody th { border-top: 0; padding: 0.1rem 0; }
  .grid td.k { font-weight: 700; }
  .grid td.plays:empty { display: none; }
  .grid td.plays::before { content: "How it plays: "; font-weight: 700; color: var(--cyan); }
  .mark { width: 1.3rem; height: 1.3rem; font-size: 0.75rem; }
  .feature { padding: 0.75rem 0.8rem 0.4rem; }
}
'''

SCRIPT = '''<script>
/* Find: shows only the rows, legend lines and feature cards that have every word typed (nothing is stored). */
(function () {
  var input = document.getElementById('find');
  var rows = Array.prototype.slice.call(document.querySelectorAll('.row'));
  var chapters = Array.prototype.slice.call(document.querySelectorAll('#manual .contents a'));
  input.addEventListener('input', function () {
    var words = input.value.toLowerCase().split(/\\s+/).filter(Boolean);
    chapters.forEach(function (link) {
      var text = document.getElementById(link.hash.slice(1)).textContent.toLowerCase();
      link.classList.toggle('match', words.length > 0 && words.every(function (word) {
        return text.indexOf(word) >= 0;
      }));
    });
    rows.forEach(function (row) {
      var text = row.textContent.toLowerCase();
      var shown = words.every(function (word) { return text.indexOf(word) >= 0; });
      row.classList.toggle('hidden', !shown);
    });
  });
})();
</script>'''

if __name__ == '__main__':
    from player_manual import manual
    path = os.path.join(ROOT, 'pages', 'play.html')
    text = open(path).read()
    text = splice(text, '<!-- manual:begin -->', '<!-- manual:end -->', manual(SETTINGS))
    text = splice(text, '/* guide:css:begin */', '/* guide:css:end */', EXTRA_CSS.strip('\n'))
    text = splice(text, '<!-- guide:begin -->', '<!-- guide:end -->', sections())
    text = splice(text, '<!-- guide:script:begin -->', '<!-- guide:script:end -->', SCRIPT)
    open(path, 'w').write(text)
    print('updated', path, sum(len(g[1]) for g in KEYS), 'keys', sum(len(g[1]) for g in SETTINGS), 'settings', len(FEATURES), 'features')
