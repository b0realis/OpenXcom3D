"""One set of chapters for the play guide and its A4 edition.

Each chapter occupies one printed page. The chapter directory, links, index
and folios use the same order. Render with make_guide.py, then print play.html
on A4 with browser headers and footers disabled. The full searchable controls
and options reference follows the book online.
"""
from html import escape

PDF = 'downloads/OpenXcom3D-Player-Manual.pdf'
SITE = 'https://b0realis.github.io/OpenXcom3D/play.html'
PROJECT = 'https://github.com/b0realis/OpenXcom3D'
# Anchor, title, lead, image, caption, reference rows, practical tip, index terms.
CHAPTERS = [
    ('release-120', 'What’s new in 1.20',
     '1.19 “polish & couch” is the stable release. Choose 1.20 Experimental to try the following changes. Keep a backup of your profile before trying a test build.',
     '', '', [
         ('Squad safety', 'A blue “Friendly fire?” beside the first-person crosshair warns when a projected shot or blast puts another squad member at risk. You decide whether to continue.'),
         ('Command wheel', 'Press Shift+Q with a mouse or use the left pad on Steam Deck. Highlight a shot to check its cost and remaining time units. Unavailable choices explain why.'),
         ('Vehicles', 'With Voxel units off, supported vehicles and turrets have eight eye-level views. Independent turrets turn on their hulls. Other units keep the sprites supplied by the game or mod.'),
         ('Creatures', 'Voxel models sample more poses for legs, tails and claws. Identical models share data. X-Piratez Church units retain their original colours with gentler highlights.'),
         ('Ceilings', 'Sealed TFTD ship cabins keep rain out. The sub pen has a steel ceiling and the UFO access lift has a recessed panel. Open decks still show sky.'),
         ('Frame rate', 'Chain explosions can stay on the GPU. Cycle F7 to the single-line display for frame time, renderer, resolution and effective scale. GPU Medium shows the correct 67% scale.'),
         ('Preferences', 'Preview and undo Recommended game options. The Deck launcher applies initial map scales once and remembers later Geoscape and Battlescape choices.'),
         ('Combat feedback', 'Overkill effects respect the mod’s threshold. Direct reaction kills skip the extra turn before collapse. In 3DIso, downed markers respect single-level view and movement costs stay centred during rotation.'),
     ], 'Already using 1.20 Experimental? Download the updated package again. The file names stay the same between hotfixes.', 'Experimental builds,Hotfixes'),
    ('setup', 'Install and upgrade',
     'You need your own copy of UFO: Enemy Unknown or Terror from the Deep. The downloads provide the engine and add-on. The original game data and large mods come separately.',
     '', '', [
         ('Windows', 'Extract the whole Windows ZIP to a writable folder. Run play.bat from the extracted folder. Keep the launcher, bin and data folders together.'),
         ('Linux', 'Extract the x86-64 archive and run ./play.sh. For the single-file AppImage, make it executable and launch it. Use the archive for the Deck template.'),
         ('macOS', 'Unzip the universal build and open OpenXcom3D.app. If macOS blocks the first launch, verify the download and use Privacy & Security → Open Anyway. The package also includes game-specific launchers.'),
         ('Steam Deck', 'In Desktop Mode, unpack the Linux archive and run ./play-deck.sh once. See the Steam Deck chapter before switching to Game Mode.'),
         ('Original data', 'Let the launcher find your Steam installation. If it misses a game, supply a UFO or TFTD folder in the profile. GEODATA, GEOGRAPH and MAPS should be directly inside it.'),
         ('Mods', 'Place the extracted mod folder under mods in your profile. Check that metadata.yml is just inside the mod folder. Enable the matching game or mod and OpenXcom3D in the Mods screen.'),
         ('Upgrading', 'Back up your profile including options, saves and mods. Keep the old build until you have opened a copied save in the new version. Avoid overwriting your only save while testing.'),
     ], 'The online guide has separate setup steps for each operating system. Pick your platform there to see the exact folders and launch commands.', 'AppImage,Downloads,Game data,Installation,Linux,macOS,Mods,Profiles,Upgrading,Windows'),
    ('first-turn', 'Your first turn',
     'Start a battle and select a soldier on the map. You can play the whole mission here or switch views as often as you like. Both views share the same turn and the same soldier.',
     'hud.png', 'The squad bar runs across the top. The selected soldier’s equipment and condition appear below.', [
         ('Enter the view', 'Press F8 or V, or click 3D. Move the mouse to look around. The compass helps you match the scene to the map.'),
         ('Take one step', 'Tap W and watch the time units (TU) change. A and D step sideways. S moves back. K kneels or stands.'),
         ('Use the interface', 'Press C or the middle mouse button to free the cursor. H shows the classic lower panel. Press C again to resume looking.'),
         ('Change soldier', 'Tab advances through the squad. Return with F8 or V. On the map, Ctrl+B recalls the mission briefing. Backspace ends your turn.'),
     ], 'Try the first turn twice with a quick save. F5 saves and F9 reloads where the campaign rules allow it.', 'Briefing,Cursor,End turn,F8,First person,Quick save,Time units'),
    ('map-view', 'Read the map in 3DIso',
     'Turn on 3DIso in 3D View to rotate the battlefield while retaining the familiar tactical commands. The numbered squad buttons and the classic lower panel still work.',
     '3diso-rotated-tftd.png', 'A rotated TFTD interior. A different viewing angle helps separate the walls from the doors.', [
         ('Turn and pan', 'Use the curved arrows for quarter turns. With FREE off, Ctrl + right-drag rotates and Ctrl + middle-drag pans. A click without dragging keeps its ordinary action.'),
         ('Adjust the view', 'Roll the mouse wheel to change floors. Ctrl + wheel zooms at the pointer. In FREE, right-drag turns and tilts, and middle-drag pans.'),
         ('Reset or swap art', 'F11 or the axis button first resets a changed view. At the original angle and zoom, press again to switch artwork for this battle. Set 3DIso art for the next battle.'),
         ('Read the floor', 'Alt shows the facing of visible units. In 1.20, single-level viewing keeps downed markers on their own floor.'),
     ], 'If a roof obscures the room, change the displayed floor first. Rotating the view alone does not change the selected level.', '3DIso,Alt,Art,Camera rotation,F11,Floors,FREE,Zoom'),
    ('movement', 'Plan a move',
     'The path preview shows the cost before you commit. On a new profile, Time Units and Energy are on and Arrows are off. An older profile can keep a different combination.',
     'readiness-3diso.png', 'The optional readiness display adds information below each squad number.', [
         ('Preview a route', 'Click the destination once to see the route and again to confirm. Change the three switches separately in Options → Battlescape → Path Preview.'),
         ('Keep a reserve', 'Hold apostrophe (\') in 3DIso, or toggle TU on the tactical map. Green keeps the reserve. Dashed amber spends it. A red cross marks an unreachable destination.'),
         ('Check the squad', 'Enable Soldier readiness under 3D View → Settings. Look for TU, reserves, done marks and warnings for low ammunition, wounds or fire. It starts off.'),
         ('If U changed', 'U opens the UFOPaedia. If apostrophe was already assigned on your profile, bind 3DIso movement range under 3D View → Controls.'),
     ], 'In 1.20 the cost labels stay centred on each step as you rotate, even with the path arrows switched off.', 'Arrows,Energy,Movement,Path preview,Readiness,Reserves,Time units,UFOPaedia'),
    ('eyes', 'Doors, steps and lifts',
     'Look at the part of the room you want to use. The camera can move smoothly while the game continues to charge time units for individual actions.',
     'ufo_shop_racks.png', 'Close scenery can block a path even when you can see over it. Return to the map to check the destination.', [
         ('Open a door', 'Face a nearby door and press O to open it without walking through. Walking into a door can open it and carry the soldier forward.'),
         ('Move precisely', 'Choose Movement → Tiles for one tile per press. The numeric keypad’s 8, 2, 4 and 6 step forward, back or sideways. Caps Lock toggles sprint.'),
         ('Look around', 'Hold left Shift with A or D to lean. Home levels the view. Turning beyond the free head movement can cost TU if Turning costs TU is on.'),
         ('Change height', 'Page Up and Page Down move vertically where a lift, ladder or flight permits. B toggles suit flight with suitable equipment. Space jumps.'),
     ], 'Walking, turning and opening doors can use the time you meant to save. Check the soldier’s remaining TU before the next step.', 'Doors,Flight,Jump,Ladders,Leaning,Lifts,Movement,Sprint'),
    ('aim', 'Read the crosshair',
     'The selected hand, action and time cost determine what a click will do. In first person, check the text at the crosshair whenever you change hands or select another soldier.',
     'trajectory.png', 'The trajectory preview shows the projected path from the game’s firing position. The view from the eye can differ.', [
         ('Select an action', 'G changes hands. Q and E open the left and right hand menus. Use the wheel or J to cycle modes. Z selects Snap and X selects Aimed where available.'),
         ('Check the view', 'Hold the right button to zoom. A blocked or offset line can indicate an obstacle near the soldier. The first-person accuracy estimate depends on the selected aiming rules.'),
         ('Confirm or cancel', 'Left-click uses the selected action. When confirmation is enabled, check the marked target before clicking again. Right-click cancels a pending action.'),
         ('On the map', 'With 3DIso, hold Shift for one precise shot. Ctrl+Shift remains available for supported spray actions. Alt controls the camera.'),
     ], 'R reloads and I opens inventory. A mod can change the actions, costs and equipment available to a unit.', 'Accuracy,Aiming,Crosshair,Exact aim,Hands,Inventory,Reload,Scope,Trajectory'),
    ('friendlies', 'Friendly fire?',
     'In 1.20 Experimental, a blue question appears above and to the left of the crosshair when the preview puts another member of your squad at risk. Your click still works as before.',
     'friendly-fire.png', 'Look just above the range reading. A teammate is in the projected path even though the trajectory line is hidden.', [
         ('Direct path', 'The game checks where the projected shot stops. An intervening wall can stop it before a teammate. With paired shots the other hand’s path is checked too.'),
         ('Blast area', 'For a projected blast, the check includes squad members on the impact floor. Any occupied square of a large teammate can count. Cover may reduce the actual effect.'),
         ('Limits', 'The estimate cannot predict scatter, later explosions or every effect across floors. It excludes the acting soldier. An unmarked shot may still be dangerous.'),
         ('Change it', 'Open 3D View → Advanced → HUD → Friendly fire warning. It starts on and works independently of the laser and blast ring. A clean HUD hides it.'),
     ], 'If the text appears, release the cursor or return to the map to check who is in front. You can change the order without paying an extra confirmation cost.', 'Blast radius,Crosshair,Friendly fire,HUD'),
    ('wheel', 'The command wheel',
     'The same eight choices are available on the Deck and, in 1.20 Experimental, by mouse. Highlighting a choice shows what it would do before you commit.',
     'desktop-wheel.png', 'Here Aimed costs 34 TU and leaves 23. Choosing a mode is separate from confirming the action.', [
         ('Mouse', 'Press Shift+Q on the map or in first person. Move toward a sector and left-click. To cancel, click the centre, right-click or press Esc.'),
         ('Steam Deck', 'Touch the left pad, slide toward a sector and lift to rest. Click the pad or press A to confirm. Click the centre or press B to cancel.'),
         ('Aimed, Auto, Snap', 'Check TU cost and TU left. An accuracy estimate appears only with a visible unit under the first-person crosshair and the game’s accuracy rules. Grey choices explain the restriction.'),
         ('Other sectors', 'Grenade and Medic open the held item’s menu or take you to inventory. Flare uses a light effect in first person. Light and Akimbo toggle their respective functions when available.'),
     ], 'A packed item stays packed until you move it in inventory. The wheel checks the soldier and equipment again when you confirm.', 'Akimbo,Command wheel,Flare,Medic,Shift+Q,Time units'),
    ('navigation', 'Find your way back',
     'The corner map keeps your view of the room open. The full tactical map helps when the route takes several turns or the squad is split across levels.',
     'minimap-tftd.png', 'The inset follows the current soldier and floor. The full map is only a keypress away.', [
         ('Corner map', 'Press Shift+M in first person. C releases the cursor. Roll the wheel over the inset to resize it. On Deck, hold L4 to toggle it and use L1 or R1 while the wheel is open to resize.'),
         ('Choose a style', 'In 3D View → Advanced → View and Camera, choose Top down for a floor plan or Isometric for raised walls. Set orientation to keep the picture fixed or turn it with your view.'),
         ('Read the symbols', 'Orange means a closed door. Cyan indicates stairs or a lift. The fading trail remembers up to 18 recent steps on this floor. Hostile dots follow squad visibility.'),
         ('Full map', 'M opens the tactical map. Tap L4 on Deck. Toggle TU there to see how far the selected soldier can move while keeping a reserve.'),
     ], 'In a maze, keep the map fixed and follow the trail back to the last junction. When you change floors, use the stairs or lift as your new landmark.', 'Compass,Doors,Minimap,Orientation,Shift+M,Tactical map,Trail'),
    ('feedback', 'Follow the action',
     'Choose how much the camera moves during a shot and how much information stays on the screen afterwards. The same projectile camera settings apply to both isometric views.',
     'map_camera.png', 'The map camera shows the selected soldier’s view. You can stay on the map while checking a sight line.', [
         ('Steady camera', 'Under Options → Advanced → OXC → Battlescape, set Projectile camera to Fixed to keep the view still. Hold Alt when confirming a shot for a single fixed action.'),
         ('Track a burst', 'Smart leaves visible targets in place. For a distant target it moves once and returns once. Pan to keep the new view. Classic follows individual rounds.'),
         ('Read the log', 'Ctrl+H opens hit history. Ctrl+Alt+H opens the turn diary. On Deck press R5 for hit history. Detailed hit log adds information when enabled.'),
         ('Kill feed', 'Enable the optional feed for recent kills and knockouts. It reports squad losses and events in sight. A gold sleep symbol marks a knockout. Contributed by tapahob in pull request #314.'),
     ], 'For less camera movement, start with Fixed. You can also reduce the helmet camera’s signal effects under Camera artifacts.', 'Alt,Camera tracking,Diary,Hit log,Kill feed,Map camera,Projectile camera'),
    ('models', 'Sprites and voxel units',
     'The art of the original game or mod supplies the characters. Choose Voxel units to change how their shapes are drawn. The 3DIso art setting controls a different choice.',
     'piratez_catwalk.png', 'X-Piratez uses its own scenery and units. A useful graphics report includes the mod version and the selected view.', [
         ('Sprites', 'With Voxel units off in 1.20, supported vehicles and mounted or fixed turrets use eight eye-level angles in first person. The Coelacanth has larger rear wheels. Other units fall back to their own sprites.'),
         ('Voxel units', 'Turn this on for models assembled from the available artwork. Look for changes in creature poses as units turn or walk. First use can take longer.'),
         ('Overrides', 'The new first-person vehicle art leaves classic iso and 3DIso artwork alone. In X-Piratez the Church units keep the original sprite colours. Voxel highlights are softer.'),
         ('Visual effects', 'Gore controls the cosmetic aftermath. With the new build, overkill effects use the mod’s threshold. Particles → All includes ambient underwater bubbles in TFTD.'),
     ], 'To compare, keep a copy of the same save and change one visual setting at a time. Include both views when reporting clipping or incorrect colours.', 'Art,Creatures,Gore,Particles,Sprites,TFTD,Turrets,Vehicles,Voxel units,X-Piratez'),
    ('handheld', 'Steam Deck',
     'In Desktop Mode run play-deck.sh once, then add that script to Steam as a non-Steam game. In Controller settings → Templates, apply OpenXcom3D - Deck. Leave Controller support on and Controller layout on Auto.',
     '', '', [
         ('Menu / View', 'The right Menu button switches between the map and the selected soldier. Tap the left View button for Escape. Hold View, move the right stick and press A for the wheel.'),
         ('Left pad', 'Touch for the wheel, slide to choose and click or press A to confirm. Lifting your finger keeps the selection. Click the centre or press B to cancel.'),
         ('Left stick / L3', 'Walk and strafe in first person. In 3DIso, flick left or right to turn 90°, up or down for floors. Recenter between steps. Click to toggle FREE and pan.'),
         ('Right pad / stick', 'Point on the map, move to an edge to scroll and look around in first person. In FREE the right stick rotates and tilts. R3 resets 3DIso or releases the first-person cursor.'),
         ('R2 / L2', 'Select or right-click on the map. In first person, use R2 for the current action and L2 to zoom. For a double click choose R2 → Simple Threshold in Steam Input and turn Turbo off.'),
         ('A, B, X, Y', 'On the map these select, go back, kneel and open inventory. In first person they jump, kneel, reload and open inventory. A, B, Menu or a trigger skips the intro.'),
         ('L1 / R1', 'Previous or next soldier. With the command wheel open in first person, shrink or enlarge the inset map.'),
         ('Rear buttons', 'L4 taps for the tactical map or holds for the inset. R4 toggles the flashlight. L5 toggles night vision. R5 opens hit history.'),
     ], 'The Deck profile shares saves and mods but has separate settings. In 1.20 the launcher respects your saved map scales after the first launch.', 'Controller layout,Game Mode,Rear buttons,Steam Deck,Steam Input,Triggers'),
    ('gamepads', 'Xbox, PS4 and Steam Controller',
     'For a standard gamepad choose Controller layout → Gamepad. Xbox names come first below, with the PlayStation equivalent second. Steam Controller users can select a Gamepad layout in Steam Input and map the right pad to the right stick.',
     'controller-keyboard.png', 'Choose a text field with the pad to open the mini keyboard. Select a key with a stick or the D-pad.', [
         ('Sticks', 'On the map, point with the left stick and scroll with the right. In first person walk with the left and look with the right. R3 frees the pointer and L3 jumps.'),
         ('A / Cross', 'Select or use the current action. RT / R2 also confirms. B / Circle goes back or kneels in first person. X / Square reloads there. Y / Triangle opens inventory.'),
         ('Switch views', 'Back / Share switches between map and first person. Start / Options opens the menu. The shoulder buttons step through soldiers.'),
         ('Text entry', 'A / Cross types. X / Square deletes the previous character. Y / Triangle changes case. The shoulder buttons move the caret. Choose Done to accept.'),
     ], 'Release the controls after changing screens. Input resumes when the pad returns to neutral. If a stick drifts, raise Controller deadzone under Advanced → Controller.', 'Controller layout,Gamepad,Keyboard,PS4,Steam Controller,Xbox'),
    ('preferences', 'Choose your settings',
     'Open Options → 3D View from the main menu or a battle. Settings contains the common choices. Advanced groups individual options. Controls lets you change bindings. Search by a word you remember.',
     '', '', [
         ('Gameplay', 'Start with Extended+ for the map camera and aiming aids. FAITHFUL stays closer to OXCE. TACTICUS adds information such as the rangefinder and step costs.'),
         ('Other presets', 'XMbl changes movement and aiming, enables 3DIso, weather and voxel units and sets render scale to 50%. FullQoL enables a broad set of conveniences. FPS changes movement and shooting rules.'),
         ('Preview', 'In 1.20, choose Recommended game options to compare your values with the proposed ones. They include map scales and path costs. Mod-locked settings stay untouched.'),
         ('Apply and undo', 'Apply changes the listed entries. Choose Undo to review the last changes and Restore to reverse them. Later manual edits are preserved. Save with OK or discard edits with Cancel.'),
         ('HUD', 'Soldier readiness is on the first settings page. In Advanced, find Friendly fire warning under HUD. HUD icon style can follow the view with Respective or use OXCE or 3D throughout.'),
         ('Scroll lists', 'Click a scrollbar arrow for one row or hold it to repeat. Right-click for the end of the list in that direction. Check Controls if a default shortcut does something else.'),
         ('Map or camera', 'The first-person minimap and map camera are separate options. Live command feed (debug) replaces normal iso for testing. Leave it off for everyday play.'),
     ], 'After choosing a gameplay preset, check the rendering options before adjusting performance. Use the same save to compare settings.', 'Advanced options,Controls,Gameplay,HUD,Presets,Recommended game options,Settings,Undo,XMbl'),
    ('speed', 'Image quality and frame rate',
     'Resolution and render scale affect the amount of work needed for a frame. The Geoscape and Battlescape scales also affect the size of the interface. Check which setting you are changing.',
     'performance-panel.png', 'The detailed F7 readout fits on one line in the upper left. Give it a moment to collect frames.', [
         ('Measure', 'Press F7 to cycle compact FPS, performance details and off in 1.20. The line gives average frame time, renderer, resolution and effective scale. Around 16.7 ms means 60 FPS and 33.3 ms means 30.'),
         ('GPU detail', 'Medium uses Display at 67% render scale. High uses 100% and adds lighting effects. If motion slows, try Auto or a lower render scale before reducing the interface size.'),
         ('Large battles', 'Compare both views in the same save. Note the map, camera angle, effects and whether units were moving. Chain explosions can stay on the GPU in 1.20.'),
         ('Steam Deck', 'The launcher targets 1280×800 handheld or 1920×1080 with a Full HD primary display. Restart after docking. Use --handheld or --1080p to force the output.'),
     ], 'Test a quiet turn and a busy one. If the dip is brief, include a save from just before it happens. A single average can hide a short pause.', 'Display,F7,FPS,Frame time,GPU,Performance,Render scale,Resolution,Steam Deck'),
    ('trouble', 'Troubleshooting and credits',
     'First check the version, game and mod on the title screen. An option marked 1.20 in this manual needs the updated experimental build. Keep the saved game that reproduces a problem.',
     '', '', [
         ('No 3D button', 'Check that OpenXcom3D is enabled for the active game. Use the executable that came with it. An ordinary OXCE install alone cannot provide this view.'),
         ('Missing data', 'Check the spelling and case of UFO or TFTD and the folders inside it. A folder nested one level too deep is easy to miss. For a mod, check its required original game and dependencies.'),
         ('No path preview', 'Open Battlescape → Path Preview. Enable Time Units and Energy. The arrows have their own switch. Click the destination again to confirm a previewed path.'),
         ('No wheel', 'Use Shift+Q during your turn with a playable soldier selected. Close other menus first. On Deck, verify the template on the Steam shortcut that actually starts the game.'),
         ('Cannot click', 'C or the middle button releases the first-person cursor. R3 does the same on a controller. Return the sticks and triggers to neutral after changing views.'),
         ('Missing bubbles', 'In TFTD, set Particles to All for the ambient underwater effect. The Effects setting can still show bubbles attached to a tile or a unit.'),
         ('Report a problem', 'Include the game and mod version, platform, screenshot, exact steps and a copy of the save. For performance issues, include the detailed F7 line. Review openxcom.log for personal paths before sharing it.'),
     ], 'OpenXcom3D by b0realis and mumble, built on OpenXcom and OpenXcom Extended. Thanks to tapahob for the kill feed and to the players who supplied reports and saves.', 'Bubbles,Credits,Game data,Help,Logs,Path preview,Reports,Troubleshooting'),
]


def manual():
    entries = [(key, title) for key, title, *_ in CHAPTERS] + [('manual-index', 'Alphabetical index')]
    index = {}
    last = len(entries) + 2
    parts = ['<section id="manual" class="gutter" aria-label="Player manual"><div class="col">']

    def folio(number):
        return (f'<div class="folio"><span>OpenXcom3D &nbsp; / &nbsp; Player manual</span>'
                f'<span>1.19 &nbsp;+&nbsp; 1.20 Experimental &nbsp; &nbsp; • &nbsp; &nbsp; {number:02}</span></div>')

    parts.append(f'''<div class="sheet cover">
<div class="bookline">OpenXcom Extended <span>Battlescape</span></div>
<div class="cover-title">OpenXcom3D</div><div class="cover-sub">Player manual</div>
<img src="img/gallery/polish-and-couch.png" width="2566" height="1606" alt="TFTD, Steam Deck controls and a first-person encounter in X-Piratez">
<p class="cover-edition">1.19 &nbsp; / &nbsp; polish &amp; couch<br>With the 1.20 Experimental update</p>
<p class="cover-link"><a href="{SITE}">b0realis.github.io/OpenXcom3D/play.html</a><br>Linux &nbsp; · &nbsp; Windows &nbsp; · &nbsp; macOS &nbsp; · &nbsp; Steam Deck</p>
{folio(1)}</div>''')
    parts.append(f'''<div class="sheet directory">
<div class="bookline">Player manual <span>December 2026</span></div>
<h2>Chapters</h2>
<p class="book-lead">Start with your first turn or jump to a control. The manual covers stable 1.19 and marks the changes in 1.20 Experimental.</p>
<div class="book-actions"><a class="pdf-link" href="{PDF}">Download PDF · {last} pages</a>
<a href="#manual-index">A–Z index</a><a href="#keys">All keys</a><a href="#settings">All settings</a></div>
<div class="contents">''')
    for num, (key, title) in enumerate(entries, 1):
        parts.append(f'<a href="#{key}"><span>{num:02}' if num < len(entries) else f'<a href="#{key}"><span>A–Z')
        parts.append(f'</span>{escape(title)}<b>{num+2:02}</b></a>')
    parts.append(f'''</div><div class="book-note">For the complete key and settings tables, see
<a href="{SITE}#keys">b0realis.github.io/OpenXcom3D/play.html</a>. The web guide also has annotated controls for both views.</div>
{folio(2)}</div>''')

    def navigation(num):
        def link(i, label):
            return f'<a href="#{entries[i-1][0]}">{label}</a>'
        prev = link(num-1, '← Previous') if num > 1 else '<a href="#manual">← Contents</a>'
        nxt = link(num+1, 'Next →') if num < len(entries) else '<a href="#first-turn">First turn →</a>'
        return f'<nav class="page-links">{prev}<a href="#manual">All chapters</a>{nxt}</nav>'

    for num, (key, title, lead, photo, caption, rows, tip, terms) in enumerate(CHAPTERS, 1):
        for term in terms.split(','):
            index.setdefault(term, []).append((num+2, key))
        parts.append(f'''<article class="sheet chapter{' illustrated' if photo else ''}" id="{key}">
<div class="bookline">Chapter {num:02}<span>OpenXcom3D</span></div>
<h2>{escape(title)}</h2><p class="book-lead">{escape(lead)}</p>''')
        if photo:
            parts.append(f'<figure><img src="img/guide/{photo}" alt="{escape(caption)}"><figcaption>{escape(caption)}</figcaption></figure>')
        parts.append('<dl>')
        for name, description in rows:
            parts.append(f'<div><dt>{escape(name)}</dt><dd>{escape(description)}</dd></div>')
        parts.append(f'</dl><div class="book-note">{escape(tip)}</div>{navigation(num)}{folio(num+2)}</article>')

    parts.append('''<article class="sheet chapter" id="manual-index">
<div class="bookline">Reference <span>A–Z</span></div><h2>Alphabetical index</h2>
<p class="book-lead">Select a page number to open its chapter. Numbers match the printed edition.</p>
<div class="alphabet">''')
    for term, links in sorted(index.items(), key=lambda pair: pair[0].casefold()):
        numbers = ' &nbsp; '.join(f'<a href="#{key}" aria-label="{escape(term)}, page {n}">{n}</a>' for n, key in links)
        parts.append(f'<div><span>{escape(term)}</span><b>{numbers}</b></div>')
    parts.append(f'''</div><div class="book-note"><a href="{PROJECT}/releases">Downloads</a> &nbsp; / &nbsp;
<a href="{SITE}">Play guide</a> &nbsp; / &nbsp; <a href="{PROJECT}/issues">Report an issue</a>
<br>github.com/b0realis/OpenXcom3D</div>{navigation(len(entries))}{folio(last)}</article></div></section>''')
    return '\n'.join(parts)
