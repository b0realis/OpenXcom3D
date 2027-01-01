"""One set of illustrated chapters for the play guide and its A4 edition.

Each chapter occupies one printed page. The chapter directory, links, index
and folios use the same order. Render with make_guide.py, then print play.html
on A4 at 100% with background graphics on and browser headers and footers off.
The searchable controls and extended options tables follow the book online.
"""
from html import escape

from manual_options import SHEETS, SHORTCUTS

PDF = 'downloads/OpenXcom3D-Player-Manual.pdf'
SITE = 'https://b0realis.github.io/OpenXcom3D/play.html'
PROJECT = 'https://github.com/b0realis/OpenXcom3D'
# Anchor, title, lead, image, caption, reference rows, practical tip, index terms.
CHAPTERS = [
    ('two-wars', 'UFO: Enemy Unknown',
     'In 1994 MicroProse published UFO: Enemy Unknown by Julian and Nick Gollop’s Mythos Games. In North America, players knew it as X-COM: UFO Defense. You command a planet’s defence and the first soldier down the ramp.',
     'ufo-defense.jpg', 'UFO Defense, original Steam store artwork. Your first day in command is 1 January 1999.', [
         ('Geneva, 1998', 'Japan’s Kiryu-Kai has spent five months trying to intercept a UFO. On 11 December, delegates meet in secret in Geneva. Their answer is the Extraterrestrial Combat Unit, known as X-COM.'),
         ('The Geoscape', 'Place your first base, watch the radar and dispatch an interceptor. When a contact comes down, send the Skyranger. Notice the day and night boundary on the globe. It matters on the ground.'),
         ('The Battlescape', 'A tiny marker on the globe becomes a dark farm. In OpenXcom3D, select the soldier at the ramp and press V. Look back at the landing gear, then press V again. Find that same spot on the map.'),
         ('After the mission', 'Your crew brings home alien technology. Choose what to study. The next time you open inventory, that first farm may have changed what you can take along.'),
     ], 'Choose New Battle to practise the controls. Start a campaign to manage the base between missions.', 'Campaigns,Geneva,MicroProse,Skyranger,UFO,X-COM'),
    ('deep-war', 'Terror from the Deep',
     'In 1995 MicroProse took the war underwater. The calendar reads 2040. A signal from the first invasion has reached something buried on the ocean floor.',
     'terror-from-the-deep.jpg', 'The original Terror from the Deep artwork from the Steam store. Players often shorten the title to TFTD.', [
         ('The first contact', 'Your bases lie under the ocean. Sonar finds contacts, submarines intercept them and the Triton carries aquanauts to the site. A report of an attack may also take you ashore.'),
         ('Before departure', 'Check the destination before equipping the crew. Some equipment only functions underwater. Open the UFOPaedia and read the entry if you are heading for a port or the decks of a ship.'),
         ('At depth', 'The seabed can look flat from above. Switch views at the Triton ramp to see ridges and ruins in profile. The water changes colour with depth. “Below the surface” explains the particle settings.'),
         ('Finding the lift', 'Ship interiors stack several similar decks. Change one level at a time on the map. In first person, Shift+M brings up a map of your current floor. Use it to recognise a landing on the return trip.'),
     ], 'Before leaving the Triton, note the shape of the wings in 3DIso. From below they can be easier to recognise than the ramp itself.', 'Aquanauts,MicroProse,Sonar,TFTD,Triton'),
    ('piratez', 'X-Piratez',
     'What if X-COM had lost? Dioxine’s campaign jumps to 2601. After centuries of alien rule, your crew of mutant pirates has its own ideas about who should own what on Earth.',
     'x-piratez.png', 'X-Piratez title art by Dioxine’s team, from the opening sequence.', [
         ('A different crew', 'Read the opening messages before browsing the stores. The crew, the hideout and the people you can raid all have a place in this world. The Bootypedia is your guide to its vocabulary.'),
         ('On the globe', 'Check the destination and the job in the briefing. After a raid, look at what the crew brought back and what it lets you research. A familiar-looking item can have very different rules here.'),
         ('On the ground', 'A walkway in Chem Town can pass above a second route through the same map square. Rotate 3DIso to find the support columns. From the walkway, switch to first person to look down through the gaps.'),
         ('From the bridge', 'In a large room, switch to the map to check which crew member is looking where. Return to the same pirate with V. If the floor below is hard to read, change levels before planning the route.'),
         ('Installation', 'Use your own UFO data. Install X-Piratez as a separate campaign, follow the version notes from its author and enable OpenXcom3D for that campaign. This mod contains mature themes.'),
     ], 'Hover over armour badges. A blue helmet marks sea gear, a yellow shield a replacement and a silver shield normal armour. A white wing means flight or floating.', 'Bootypedia,Campaigns,Chem Town,Dioxine,Mods,X-Piratez'),
    ('x-files', 'The X-Com Files',
     'On 26 December 1996, your new bureau has a small staff, a stack of strange reports and a direct line to the United Nations. The first invasion is still two years away.',
     'x-com-files.jpg', 'The globe emblem from The X-Com Files by Solarius Scorch and contributors, as featured on mod.io.', [
         ('An early start', 'An animal sighting or a tip about a cult can begin an investigation. Read the mission objective before sending agents. The report you need may depend on bringing something back.'),
         ('Case files', 'Look at the new entries after each investigation. A dossier can connect a suspect to an organisation. A research result may give you access to a new kind of transport or a larger field team.'),
         ('Small teams', 'In a cramped building the inset map helps you recognise doors behind your agent. With an attack dog selected, check the upper-right action menu for its built-in scanner.'),
         ('Installation', 'The X-Com Files is a separate campaign using your UFO data. Check the mod’s engine requirement before upgrading, then select the campaign and enable OpenXcom3D in Mods.'),
     ], 'Press Ctrl+B on the map to read the mission briefing again. When a case sends you to an unfamiliar site, start by checking the objective.', 'Campaigns,Dossiers,Mods,Scanner,Solarius Scorch,The X-Com Files'),
    ('twots', 'The World of (Terrifying) Silence',
     'A splash on the suit. A stream of green bubbles. In Nord’s expansion for Terror from the Deep, the danger can linger after the shot. Bring a Chemical Neutralizer on the dive.',
     'twots-turtle.png', 'The Turtle from eight angles, one mount per row. Turn off Voxel units to see these sprites in first person.', [
         ('Your first dive', 'Install TFTD and check for mods/TWoTS/metadata.yml. On Mac the mods folder beside the app also works.'),
         ('Start the game', 'On Windows, choose Play TWoTS in Start or run Play-TWoTS.bat in the ZIP folder. Use Play-TWoTS.command on Mac or ./play-twots.sh on Linux. For AppImage use --twots or --steam-deck --twots on Deck.'),
         ('Acid on the suit', 'With particles on, look for a splash, then green droplets on land or bubbles underwater. The neutralizer works underwater. A fatal coating can leave a charred body with Gore on.'),
         ('Infinite Gauss', 'XcomUtil can give the three original Gauss weapons unlimited ammo. The TWoTS automatic and sniper variants still need clips.'),
     ], 'The launcher keeps saves in xcom2-twots and settings in twots/options.cfg. To continue an older campaign, copy its save into xcom2-twots.', 'Acid,Chemical Neutralizer,Infinite Gauss,TWoTS,Turtle'),
    ('setup', 'Install and upgrade',
     'Back up your profile before updating. Extract each archive into a new, empty folder. Never merge it with OpenXcom, OXCE, an older OpenXcom3D build or a mod bundle. Supply your own UFO or TFTD data.',
     '', '', [
         ('Windows', 'Run Setup when available, then open OpenXcom3D from Start. Select the old folder containing play.bat to copy missing saves and mods. For updates, leave the import field blank. For a portable copy, extract the ZIP and run play.bat.'),
         ('Linux', 'Extract the x86-64 archive and run ./play.sh. For the single-file AppImage, make it executable and launch it. Use the archive for the play-deck.sh script.'),
         ('macOS', 'Unzip the universal build and open OpenXcom3D.app. If macOS blocks the first launch, verify the download and use Privacy & Security → Open Anyway. The package also includes game-specific launchers.'),
         ('Steam Deck', 'In Desktop Mode, extract the Steam Deck ZIP. Run ./play-deck.sh once. Add the script to Steam with Proton off.'),
         ('Original data', 'Let the launcher find your Steam installation. If it misses a game, supply a UFO or TFTD folder in the profile. GEODATA, GEOGRAPH and MAPS should be directly inside it.'),
         ('Mods', 'An empty user/mods folder is normal in a fresh portable release. The game loads its own add-on from data/standard/OpenXcom3D. Leave the old OpenXcom3D mod behind.'),
         ('Upgrading', 'Update shortcuts and launch once. If the profile is the same, keep it as it is. For a new profile, quit and copy only campaign saves and matching third-party mods. Let the game create options.cfg and battle.cfg. Reapply preferences in Options.'),
     ], '“Possible mixed install” means the game found another engine or extra files. OK only closes the message. Start again in a clean folder. Keep the old folder if the new profile links to game data or mods there.', 'AppImage,Downloads,Game data,Installation,Mixed install,Linux,macOS,Mods,Profiles,Upgrading,Windows'),
    ('profiles', 'Find your saves and mods',
     'Options → Folders shows the active user, save and config folders. Mods → Open takes you to the mods folder. Check these paths in both versions before moving any files.',
     '', '', [
         ('Windows Setup', r'Documents\OpenXcom3D holds saves, mods and settings. Use Open Mods Folder in Start. Updates and uninstall keep this profile.'),
         ('Windows ZIP', 'Each portable copy has its own user folder beside play.bat. Its mods go in user/mods.'),
         ('Linux and Deck archives', 'The unpacked Linux archive and Steam Deck ZIP each use the user folder beside the launcher. Within one installation, play.sh and play-deck.sh share saves and mods. Deck settings go in user/steamdeck/options.cfg.'),
         ('Linux install', 'The AppImage and standard install reuse your XDG profile. Saves and mods default to ~/.local/share/openxcom3d and settings to ~/.config/openxcom3d. Deck settings are in its steamdeck subfolder.'),
         ('macOS', 'The app reuses ~/Library/Application Support/OpenXcom3D. Paste this path into Finder → Go → Go to Folder. Keep any linked mods beside the old app in place.'),
         ('Original data', 'UFO/GEODATA is a useful check. If you see UFO/UFO/GEODATA, move the inner game folder up one level. The same check applies to TFTD. Keep the original file names.'),
         ('Campaigns', 'Copy saves (.sav), autosaves and quicksaves (.asav) to the matching folder. Use xcom1 for UFO, xcom2 for TFTD, xcom2-twots for the TWoTS launcher or the mod’s own folder. Keep any newer saves in the destination.'),
         ('Add a mod', 'Use the same mod version as your campaign. Extract it under mods in your profile. Look for mods/ModName/metadata.yml. In Mods choose the right base game and enable OpenXcom3D and any required add-ons.'),
     ], 'Check the base game, shortcut and save folder first. A different profile can look like an empty campaign list. Test a copy of your save before retiring the old installation.', 'AppImage,Backups,Folders,Game data,Installation,macOS,Mods,Profiles,Saves,Steam Deck,Windows'),
    ('first-setup', 'Before your first battle',
     'Open Options → 3D VIEW → Settings. Choose Gameplay first, then Renderer and Graphics detail. For a first patrol, leave Gameplay on Extended+ and choose New Battle.',
     '', '', [
         ('FAITHFUL', 'Prefer the familiar OXCE rules and display? Try this for a soldier’s view with few extras. Press V at the ramp to look out, then V again to plan your next move on the map.'),
         ('Extended+', 'The default adds a camera over the map, unit names, hitboxes, exact aim and a kill feed. Try watching the soldier at the door while you move a teammate into position.'),
         ('TACTICUS', 'For more information before you commit, choose this for step costs, a rangefinder, full shot details, a small minimap and indicators for wounded soldiers and low ammunition.'),
         ('XMbl', 'Try this for a rotating 3DIso map, voxel units, weather and extra moves. Lean around corners, jump or fire two weapons. Watch your footing as falls can cause injury.'),
         ('More options', 'FullQoL adds features such as a live scanner and instant chain explosions. FPS changes how you move, turn and shoot. Custom remembers individual adjustments.'),
         ('Renderer', 'CPU with Medium detail is the desktop default. Try GPU with Medium detail on integrated graphics or a dedicated card. Switch back to CPU if the picture looks wrong. On Steam Deck, start with play-deck.sh and keep its graphics profile.'),
         ('Graphics detail', 'Try Low if turning feels slow. For a sharper picture try GPU High. Press F7 twice and turn at the same spot in a save to compare frame times. Lower is smoother.'),
     ], 'In first person, press C or click the middle mouse button to free the cursor. To change your setup during battle, press Esc and open Options → 3D VIEW.', 'First setup,Gameplay,Graphics detail,Presets,Renderer,Steam Deck,TACTICUS,XMbl'),
    ('campaign-loop', 'From the globe to the ramp',
     'On the Geoscape the clock runs for the whole organisation. On the Battlescape each soldier has a personal budget of time units for the turn.',
     '../city_dusk.png', 'A city at dusk. The sky and the lights tell you more about conditions here than the marker on the globe did.', [
         ('A short game', 'Choose New Battle and pick a mission and terrain. Check your squad and equipment. You can experiment here without advancing a campaign.'),
         ('A campaign', 'New Game begins on the globe. Site a base, check personnel and stores, and assign a squad to a transport. Time advances research, construction and travel together. Slow the clock when a contact appears.'),
         ('At the site', 'Send the transport to a reachable mission. Read the briefing and review the inventory screen before deployment. Mods can change the objective and where the squad must finish. On the map, Ctrl+B recalls the briefing.'),
         ('Coming home', 'End Turn hands play to the other side. Aborting can leave people behind, so read the evacuation prompt. Back at base, review casualties and recovered items.'),
     ], 'A new discovery can change your next expedition. Check Research back at base and press U in battle to read the UFOPaedia entries you have already unlocked.', 'Abort mission,Base,Battlescape,Briefing,Campaigns,Ctrl+B,End turn,Geoscape,New Battle,Research,UFOPaedia'),
    ('first-turn', 'Your first turn',
     'Select a soldier on the map. Look for the white fence in both views below. Try the same exercise with a landmark outside your own transport.',
     'map_camera.png', 'Ondrej Masek sees the fence through the open ramp. Enable Map camera for the inset at the upper left.', [
         ('Enter the view', 'Press F8 or V, or click 3D. Move the mouse. Find your landmark and check its direction on the compass. Home looks straight ahead again.'),
         ('Take one step', 'Tap W and watch the time units (TU) change. A and D step sideways. S moves back. K kneels or stands.'),
         ('Use the interface', 'C or middle click frees the cursor. The blue hint shows your bindings. C resumes looking and F8 opens the map by default. On Deck use R3 and Menu.'),
         ('Change soldier', 'Tab advances through the squad. Return to the map with F8 or V. It centres on the selected soldier. Backspace ends the turn for the whole squad.'),
     ], 'Try the turn twice. Use F5 to save before the first step, then F9 to reload where the campaign rules allow it. Try the same move on the map and compare the cost.', 'Briefing,Cursor,End turn,F8,First person,Map camera,Quick save,Time units'),
    ('soldier-hud', 'Read the soldier’s display',
     'You are looking through Ondrej’s eyes. A Sectoid has appeared on the road. Press C to free the pointer and inspect the controls.',
     'hud.png', 'Red identifies the unit under the crosshair. Blue at bottom left identifies your soldier.', [
         ('View controls', 'ISO opens the map, HUD the lower panel and INV the inventory.'),
         ('Squad strip', 'The highlighted number marks your soldier. Click a number to switch soldiers. Hover with the pointer free to inspect a card.'),
         ('Enemy list', 'These numbered contacts are separate from the squad strip. Press 1 to 9, or 0 for the tenth, to look toward a visible contact.'),
         ('Action readout', 'SNAP is selected. The display gives a 40% chance and a cost of 10 TU. Ondrej has 60 TU left, shown in green at bottom left.'),
         ('Soldier panel', 'R and L identify the two hands. Scaled bars adjust separately. A soldier with 150 of 200 health has a three-quarter bar. Other soldiers keep their scale.'),
     ], 'Press ] once to hide the 3D display, again for a clean picture, and a third time to restore it. If the classic lower panel is in the way, toggle H.', 'Ammunition,Compass,Contacts,Cursor,Enemy list,HUD,Inventory,Soldier card,Squad strip,Stat bars,Time units'),
    ('map-view', 'Read the map in 3DIso',
     'Turn on 3DIso in 3D View to rotate the battlefield while retaining the familiar tactical commands. The numbered squad buttons and the classic lower panel still work.',
     '3diso-hud-tftd.png', 'In this TFTD mission the small yellow arrow picks out the selected aquanaut near the hatch.', [
         ('Camera controls', 'Use the curved arrows for quarter turns. With FREE off, Ctrl + right-drag rotates and Ctrl + middle-drag pans. In FREE, omit Ctrl.'),
         ('Squad strip', 'Select a numbered soldier or use the arrows at the ends. Press V for that soldier’s view. Alt shows the facing of visible units.'),
         ('Reset or swap art', 'F11 or the axis button resets a changed view. At the original angle and zoom, press again to switch art for this battle. 3DIso art sets the next battle’s default.'),
         ('Floor controls', 'With FREE off, the wheel changes floors and Ctrl + wheel zooms. In FREE these swap. The level arrows work either way.'),
     ], 'Lower the displayed floor to see under a roof. Turn on 3DIso smooth jumps to glide between soldiers and events. Keyboard and edge scrolling stay smooth either way.', '3DIso,Alt,Camera rotation,F11,Floors,FREE,Smooth jumps,Zoom'),
    ('iso-toolbar', 'The 3DIso top bar',
     'Read the strip from left to right. These are the TFTD buttons. UFO and mods use their own palettes. You can move the camera freely without spending a soldier’s time units.',
     '', '', [
         ('3D', 'Enter the selected soldier’s view. V or F8 switches back. Taking control during a walk stops that order. A shot already in flight continues.'),
         ('INV', 'Open the selected soldier’s inventory with this button or I. Check both hands before moving ammunition. The usual inventory costs apply.'),
         ('Axis', 'F11 or the three-pronged symbol resets a changed view. At the original angle and zoom, use it again to switch art for this battle.'),
         ('FREE', 'Right-drag to rotate and tilt. Middle-drag to pan. Roll the wheel to zoom or hold Ctrl and roll to change floors. Switch FREE off to keep this angle. Right-click FREE to reset.'),
         ('Rotation', 'The two curved arrows turn the map a quarter turn in opposite directions. Look behind a wall without turning the soldier.'),
         ('Chevrons', 'The small arrows at the ends of the squad strip select the previous or next soldier. Right-click or scroll over one to browse without changing selection.'),
         ('Squad', 'Click a number to select that soldier. Hover for a card or right-click for Soldier Cam. Roll the wheel over a number to inspect the next soldier.'),
         ('Compass', 'When the map turns, read the letters against the fixed pointer at the top. The yellow marker gives the soldier’s facing. Enable Compass to see it.'),
         ('END', 'Backspace or END ends the turn for everyone. Check the reserve bars first. The launch control can temporarily replace END.'),
     ], 'With FREE off, hold Ctrl for the same drags. The wheel changes floors and Ctrl + wheel zooms. The level buttons on the bottom panel always change the displayed floor.', '3DIso,Axis button,Camera rotation,Compass,END,FREE,Inventory,Soldier Cam,Squad strip'),
    ('iso-panel', 'The lower control panel',
     'Read the seven pairs from left to right, upper button first. The first pair moves the soldier. The second moves the camera. Try them beside a grav lift.',
     'panel-strip', 'TFTD. The left hand is empty and the right holds a loaded weapon. The centre panel shows Jakub’s remaining TU, energy, health and morale.', [
         ('Move unit', 'Send the selected unit up or down a level. The unit needs a way to travel vertically, such as a grav lift or a flying suit. Moving can cost TU.'),
         ('View level', 'Look one floor higher or lower without moving anyone. Use these arrows to inspect a roof, then lower the floor to look into the building.'),
         ('Map / kneel', 'Open the minimap. The lower button makes the soldier kneel or stand. Check the cost before crouching if you need to shoot this turn.'),
         ('Kit / centre', 'Open inventory, as with INV. The lower button brings the selected soldier back to the centre of the view.'),
         ('Next / done', 'Select the next soldier, or right-click for the previous one. Below, mark this soldier done and move on. Right-click that button to undo the last such selection.'),
         ('Links / menu', 'Open the OXCE links menu, or toggle layers if that menu is disabled. The question mark opens the pause menu, like Esc.'),
         ('End / abort', 'End the whole squad’s turn. The lower button opens the abort mission screen. Check who is in the exit area before confirming.'),
         ('Reserves', 'Keep no TU back, or reserve enough for Snap, Aimed or Auto. The kneeling switch adds the cost of crouching. Click the name to see detailed stats.'),
     ], 'Click a hand to choose an action. Right-click it to toggle the reaction-fire hand. That marker is separate from akimbo. In first person, H brings up the classic panel.', 'Abort mission,End turn,Hands,Kneeling,Map controls,Reserves'),
    ('movement', 'Plan a move',
     'The path preview shows the cost before you commit. By default you see the time and energy costs without arrows. You can change each of these three settings independently.',
     'readiness-3diso.png', 'The red message explains why the route stops here. The selected aquanaut cannot reach this tile this turn.', [
         ('Preview a route', 'Click once for the route. Steps you cannot afford turn red in 3DIso. Click again to confirm. Adjust the display under Options → Battlescape → Path Preview.'),
         ('Keep a reserve', 'Hold apostrophe (\') in 3DIso, or toggle TU on the tactical map. Green keeps the reserve. Dashed amber spends it. A red cross marks an unreachable destination.'),
         ('Check the squad', 'Enable Soldier readiness under 3D View → Settings. Blue shows the reserve. Green turns yellow at a quarter of base TU free. An empty cartridge means the active item is empty.'),
         ('Read the numbers', 'With 42 TU left and 18 reserved, you have 24 to spend. A route costing 26 is affordable, but it uses 2 of the reserve. Check Energy as well.'),
     ], 'Rotate or zoom to read a crowded route. The costs stay centred on each step. If apostrophe is taken, rebind 3DIso movement range in Controls.', 'Arrows,Energy,Movement,Path preview,Readiness,Reserves,Time units'),
    ('eyes', 'Doors, steps and lifts',
     'Look at the part of the room you want to use. The camera can move smoothly while the game continues to charge time units for individual actions.',
     'ufo_shop_racks.png', 'Close scenery can block a path even when you can see over it. Return to the map to check the destination.', [
         ('Open a door', 'Face a nearby door and press O to open it without walking through. Walking into a door can open it and carry the soldier forward.'),
         ('Move precisely', 'Choose Movement → Tiles for one tile per press. The numeric keypad’s 8, 2, 4 and 6 step forward, back or sideways. Caps Lock toggles sprint.'),
         ('Look around', 'Enable Lean → Peek or Tilt, then hold left Shift with A or D. Home levels the view. Turning beyond the free head movement can cost TU if Turning costs TU is on.'),
         ('Change height', 'Use Page Down to descend under power. Cutting flight with B drops you. With Fall damage on, press again to confirm a drop or push again at a ledge. Ladders and ramps are safe.'),
     ], 'Sprint and en passant (P) keep you moving past a new sighting. If incoming fire stops you, release the movement keys and press again. For a careful first walk, leave both off.', 'Doors,Flight,Jump,Ladders,Leaning,Lifts,Movement,Sprint'),
    ('darkness', 'After dark',
     'A warehouse looks very different through green night vision. Before changing the display, pick a landmark on the map such as a window or the corner of the transport.',
     'night_vision_laser.png', 'Night vision in a dark interior. Compare the detail under the crosshair with the edge of the room.', [
         ('Night vision', 'Press N or Scroll Lock to toggle night vision. On Steam Deck use L5. It is a useful way to read dark scenery. The squad still has to discover an enemy before its marker appears.'),
         ('Flashlight', 'F puts a spot of light where you look. R4 does the same on Deck. Move the view across the doorway to see which surfaces are close to you. This light only affects the 3D picture.'),
         ('Suit light', 'L changes the game’s personal lighting for the squad. This affects the light on the actual tiles and can make the soldiers easier to see at night.'),
         ('Tactical flare', 'T adds a light effect to the 3D view without spending TU. An inventory flare is a separate game item with its own rules.'),
     ], 'For the same unexplored areas in both views, set Fog of war in 3D to As map. Unseen terrain controls the appearance of the scenery beyond the familiar area.', 'Darkness,Flashlight,Flare,Fog of war,Lighting,Night vision,Suit light,Unseen terrain'),
    ('navigation', 'Find your way back',
     'The corner map keeps your view of the room open. The full tactical map helps when the route takes several turns or the squad is split across levels.',
     'minimaps', 'The same base corridor in Isometric (left) and Top down (right). The yellow arrow marks your soldier. The cone shows where you are looking.', [
         ('Corner map', 'Press Shift+M in first person. C releases the cursor. Roll the wheel over the inset to resize it. On Deck, hold L4 to toggle it and use L1 or R1 while the wheel is open to resize.'),
         ('Choose a style', 'The default is a fixed isometric map. Choose Top down for a floor plan, or View up to see more ground ahead. Auto fits 15, 22 or 30 tiles across. Set a fixed range to keep the same area as you resize.'),
         ('Read the symbols', 'Orange marks doors, cyan marks stairs and lifts. Grenades pulse in sight. A rim flash means a hit, a faint one a near miss. Pink points up, dark red down. Red means level or unknown.'),
         ('Full map', 'M opens the tactical map. Tap L4 on Deck. Toggle TU there to see how far the selected soldier can move while keeping a reserve.'),
     ], 'In a maze, keep the map fixed. Follow the trail of your last 18 steps on this floor back to the last junction.', 'Compass,Doors,Minimap,Shift+M,Tactical map,Trail'),
    ('aim', 'Read the crosshair',
     'The selected hand, action and time cost determine what a click will do. In first person, check the text at the crosshair whenever you change hands or select another soldier.',
     'trajectory.png', 'The trajectory preview shows the projected path from the game’s firing position. The view from the eye can differ.', [
         ('Select an action', 'G changes hands. Q and E open the left and right hand menus. Use the wheel or J to cycle modes. Z selects Snap and X selects Aimed where available.'),
         ('Check the view', 'Hold the right button to zoom. A blocked or offset line can indicate an obstacle near the soldier. The first-person accuracy estimate depends on the selected aiming rules.'),
         ('Confirm or cancel', 'Left-click uses the selected action. When confirmation is enabled, check the marked target before clicking again. Right-click cancels a pending action.'),
         ('On the map', 'With 3DIso, hold Shift for one precise shot. Ctrl+Shift remains available for supported spray actions. Alt controls the camera.'),
     ], 'R reloads and I opens inventory. A mod can change the actions, costs and equipment available to a unit.', 'Accuracy,Aiming,Crosshair,Exact aim,Hands,Inventory,Reload,Scope,Trajectory'),
    ('fire-modes', 'First-person crosshairs',
     'The shape tells you which action a click will perform. Look at it again after changing hands with G. Use the wheel or J to cycle actions, or open a hand menu with Q or E.',
     '', '', [
         ('Snap', 'An open cross with a central dot. Press Z for a quick single shot if the weapon supports it. Check the TU left for returning to cover.'),
         ('Aimed', 'The ring around the cross means Aimed. Press X to select it. Holding the right mouse button magnifies the view independently of the firing mode.'),
         ('Auto', 'Brackets surround a small cross. The dots underneath show the burst length, up to six. Here the weapon fires three rounds. Read the ammunition display for rounds left.'),
         ('Throw', 'A dotted arc ends in a landing ring. Follow the preview to the floor. A low ceiling or a lintel can stop a throw that looks clear at eye level.'),
         ('Launch', 'A diamond surrounds the aiming point. This is the launcher action. For guided ammunition, check the route and final waypoint before firing.'),
         ('Melee', 'Three slashes mean a close attack. Get within reach. If the weapon also fires, check the shape before clicking at point-blank range.'),
         ('Psi', 'Concentric rings mark panic or mind control. Read the action name to tell them apart. Both use the same symbol.'),
         ('Use / prime', 'A small square marks an item action, including priming or disarming a grenade. After setting the fuse, select Throw and look for the arc.'),
     ], 'Yellow means the action is available. Psi uses violet. Red means check ammunition, range and TU. Grey means the soldier cannot act now. A plain small plus appears with no firing action.', 'Auto fire,Crosshair,Fire modes,Launch,Melee,Psi,Throw'),
    ('impact-icons', 'After the shot',
     'Look at the diagonals around the crosshair for the result of a strike. The small symbols beside it have different jobs. A shield reports a result. A door tells you what you are pointing at.',
     'crosshair_marks.png', 'Left, the green door next to the sight. Right, the shield after a round failed to hurt the Sectoid.', [
         ('Hit', 'Four short white ticks and a single sound confirm a hit. For the amount, enable Damage numbers. A target can still be standing.'),
         ('Kill', 'Four longer red ticks and a double sound signal a kill. The red diagonals appear after the strike. A red centre sight before firing means you cannot use the action.'),
         ('No harm', 'The blue shield appears below and left of the sight. Armour, resistance or a zero damage roll can all produce it. Check your ammunition and the target’s armour.'),
         ('Door', 'A green door appears to the left when the sight rests on a door. Move within reach and right-click to open it without walking through.'),
     ], 'OFF or BLOCKED describes the predicted shot before you fire. The blue Friendly fire? warning concerns a teammate in the line of fire. The yellow triangle warns of blast danger.', 'Blue shield,Doors,Hit marks,Kill marks,No harm'),
    ('field-icons', 'Squad and casualty signs',
     'Match the numbered markers to the buttons at the right. Press 1 through 0 to turn towards a contact. The small signs over a downed unit describe its condition and can appear together.',
     'marker-pair', 'Enemy markers on the left. On the right, the squad’s wounded and those close to passing out.', [
         ('Enemies', 'Red means this soldier sees the target. Green means a teammate sees it. With Clear shot, yellow means the line is clear even though this soldier cannot see the target.'),
         ('Squad', 'With Wounded markers, blue picks out the wounded and purple warns of a soldier close to passing out. Check health and stun before sending help.'),
         ('Burning', 'A flame means the unit is on fire. Watch for more damage as the turn changes.'),
         ('Bleeding', 'A drop marks fatal wounds. Check the wound count and bring a medi-kit to a survivor before ending the turn.'),
         ('Shock', 'A lightning bolt warns of health loss each turn. The unit can deteriorate even without a new hit.'),
         ('Unconscious', 'The sleeping sign marks an unconscious unit. Check for other symbols before deciding that it is safe to leave them.'),
     ], 'Damage numbers use red for health, blue for armour and purple for stun. White shows energy shield loss. Grey zero means no damage. HUD icon style changes the artwork of the selected arrow and downed markers.', 'Bleeding,Damage numbers,Enemy markers,Fire,Unconscious units,Wounded markers'),
    ('friendlies', 'Friendly fire?',
     'In first person, look just above the crosshair before you fire. The blue warning asks you to check a teammate. The yellow triangle asks you to check your own position.',
     'friendly-fire.png', 'Look just above the range reading. A teammate is in the projected path even though the trajectory line is hidden.', [
         ('Direct path', 'The game checks where the projected shot stops. An intervening wall can stop it before a teammate. With paired shots the other hand’s path is checked too.'),
         ('Blast area', 'The triangle takes priority if both you and a teammate are at risk. Check the impact floor before firing. A single square of a large unit can be enough.'),
         ('Limits', 'Cover can reduce damage. Scatter, chain reactions and effects on other floors can reach beyond the preview. You decide whether to fire.'),
         ('Change it', 'Open 3D View → Advanced → HUD → Friendly fire warning. It starts on and works independently of the laser and blast ring. A clean HUD hides it.'),
     ], 'Press C to check the squad strip or F8 to inspect the line from above. Resume mouse look with C. The warning never spends TU or adds a confirmation click.', 'Blast radius,Crosshair,Cursor,Friendly fire,HUD,Warnings'),
    ('blast-preview', 'How far will the blast reach?',
     'The shot clears the hatch. Will the aquanaut clear the explosion? Find the soldier under the yellow arrow and follow the orange line behind their boots.',
     'blast-comparison', 'Both previews use the same impact point and radius in 3DIso. Switching to Bubble reveals the height of the blast.', [
         ('Set the preview', 'Open Options → 3D View → Advanced → HUD → Blast radius. Choose Ring, Bubble or Off. Aim in first person or 3DIso with a grenade, proximity grenade, rocket or explosive round.'),
         ('Ring', 'Trace the line along the floor. The game uses the loaded round and its remaining power at the predicted impact. Try moving the aim point away from the ramp until the line clears your squad.'),
         ('Bubble', 'A low dome makes the height easier to judge. Bright lines mark where it meets terrain and units. A gap in the rim can mean an object cuts across it. Check the floor above and below.'),
         ('Read the colour', 'Orange marks high explosive, green plasma and red laser or fire. Smoke and stun use grey. A different load can change both the colour and the reach.'),
         ('Off', 'Hides the shape. You can keep the separate Friendly fire warning on. The blast preview also works with the trajectory line hidden.'),
     ], 'The outline estimates reach in the open. Cover can stop damage, a miss can move the impact, and an exploding tank can start a second blast. Check the surroundings before you fire.', '3DIso,Blast radius,Bubble,Explosives,Friendly fire,Grenades,HUD,Ring,Rockets'),
    ('wheel', 'The command wheel',
     'Use the mouse or the Steam Deck’s left pad to open the eight commands. Highlight an action to check its cost and how much time you would have left.',
     'desktop-wheel.png', 'Here Aimed costs 34 TU and leaves 23. Choosing a mode is separate from confirming the action.', [
         ('Mouse', 'Press Shift+Q on the map or in first person. Move toward a sector and left-click. To cancel, click the centre, right-click or press Esc.'),
         ('Steam Deck', 'Touch the left pad, slide toward a sector and lift to rest. Click the pad or press A to confirm. Click the centre or press B to cancel.'),
         ('Aimed, Auto, Snap', 'Check TU cost and TU left. An accuracy estimate appears only with a visible unit under the first-person crosshair and the game’s accuracy rules. Grey choices explain the restriction.'),
         ('Other sectors', 'Grenade and Medic open the held item’s menu or take you to inventory. Flare uses a light effect in first person. Light and Akimbo toggle their respective functions when available.'),
     ], 'A packed item stays packed until you move it in inventory. The wheel checks the soldier and equipment again when you confirm.', 'Akimbo,Command wheel,Flare,Medic,Shift+Q,Time units'),
    ('kit', 'Hands and inventory',
     'Both views use one inventory. If a command goes missing, check the soldier’s name, active hand and selected action, in that order.',
     'ufo_motion_scanner.png', 'The motion scanner has a display of its own. The optional live mode keeps updating it as the battle advances.', [
         ('Find an action', 'Q opens the left hand and E opens the right. G cycles usable hands and any built-in equipment. A vehicle or a mod creature can have actions even with empty hands.'),
         ('Inventory', 'I opens the inventory. Check the item’s location and the TU cost before moving it. R requests a compatible reload. To choose a particular ammunition type yourself, use the inventory.'),
         ('Two hands', '1H pairs one-handed guns. Full also permits two-handed guns. Both need Snap or Auto. Straight shots alternate unless Volley sends both together. Arcing shots fire in sequence.'),
         ('Scanner', 'The scanner picks up movement on all floors. After a scan, hold Alt in ISO or 3DIso this turn. Yellow arrows point above or below the floor in view. A diamond means this floor. Live mode stays on through the enemy turn.'),
     ], 'In first person, Y toggles your chosen Akimbo mode. On the map, Ctrl+Shift+click a weapon to cycle through volley, alternating fire and off. The marks also apply to reaction fire.', 'Akimbo,Alt,Ammunition,Attack dog,Hands,Inventory,Motion scanner,Reload,The X-Com Files,Volley'),
    ('casualties', 'When someone goes down',
     'A body on the ground can be an unconscious squad member. Check the unit information and the hit log before you decide what happened.',
     'ufo_medikit_teammate.png', 'Medi-kit selected in first person. The name beside the crosshair identifies the intended patient.', [
         ('Find the unit', 'Ctrl+H opens hit history. On Deck use R5. If the optional kill feed is on, a gold sleep symbol marks a knockout. Check the displayed floor in 3DIso before looking for a downed marker.'),
         ('Standing patient', 'Select a soldier with a medi-kit in hand. Aim at a neighbouring unit, including a diagonal neighbour. The game can charge for turning to face the patient. Check the displayed name.'),
         ('At your feet', 'For a body on the ground, move onto its tile and look down. A body in the next square is out of reach for this action. The standard kit cannot treat its own user, although some mods allow it.'),
         ('Read the result', 'Use the kit’s own panel to check remaining uses and wound counts. With Blood trails enabled, drops stop once all fatal wounds are treated. Old marks on the floor can remain.'),
     ], 'On the readiness strip, a pulsing red edge means fire or a fatal wound. It is a prompt to inspect the unit. A grey strip with a tick means you marked the unit done.', 'Blood trails,Downed markers,Fatal wounds,Hit log,Knockout,Medi-kit,Readiness,Unconscious units,Wounds'),
    ('feedback', 'Follow the action',
     'Choose how much the camera moves during a shot and how much information stays on the screen afterwards. The same projectile camera settings apply to both isometric views.',
     'ufo_quick_death_card.png', 'Fred Katunda has the view now. The small red image belongs to Ondrej, the soldier from “Read the soldier’s display”.', [
         ('Steady camera', 'Under Options → Advanced → OXC → Battlescape, set Projectile camera to Fixed to keep the view still. Hold Alt when confirming a shot for a single fixed action.'),
         ('Track a burst', 'Smart follows single shots that leave the screen and holds the target during bursts. It shows off-screen explosions and the final impact, then returns once unless you pan or change floors. Classic tracks each round.'),
         ('Read the log', 'Ctrl+H opens hit history. Ctrl+Alt+H opens the turn diary. On Deck press R5 for hit history. Detailed hit log distinguishes knockouts, kills and obliterations.'),
         ('Kill feed', 'The feed clears camera cards and readiness bars. It names allies and civilians when the mod supplies a type. Gold Zs mean a knockout.'),
         ('Aftermath', 'Gore offers Basic stains, spray and charring. Add underwater blood with +Water, visor splashes with +Lens or both with All. Check the floor below for fallen bodies.'),
     ], 'For less camera movement, start with Fixed. You can also reduce the helmet camera’s signal effects under Camera artifacts.', 'Alt,Camera cards,Camera tracking,Diary,Gore,Hit log,Kill feed,Projectile camera'),
    ('seabed', 'Below the surface',
     'One day you step out of the Triton onto the deck of a ship. On the next call, you find yourself suspended several levels above the seabed.',
     'tftd_ruins.png', 'Terror from the Deep. The cyan columns give this aquanaut a landmark to recognise on the way back.', [
         ('Read the depth', 'The shallowest underwater missions retain the familiar colours. Deeper missions shift the 3D palette. If you need a point of comparison, check a familiar suit or the light around the transport.'),
         ('Check the level', 'B toggles movement through the water for a suitable suit. Look for SWIM. Page Up and Page Down change your soldier’s height where allowed. The wheel on the map changes the floor you are viewing.'),
         ('Find the hatch', 'Open the inset with Shift+M and locate the last stairs or lift. If your route disappears after a change of level, use M to inspect the full map and check which floor holds the entrance.'),
         ('Water and rain', 'Choose Particles → All for ambient bubbles. Effects keeps bubbles from units and tiles. Rain stays outside sealed cabins. On open water, bullets throw up spray and plasma adds steam. With Gore set to +Water or All, blood briefly clouds the surface.'),
     ], '“We counted the portholes twice on the way out. Coming back, we discovered the ship had another side.”', 'Bubbles,Depth,Floors,Particles,Rain,SWIM,TFTD,Triton,Underwater,Weather'),
    ('field-files', 'The identification desk',
     'Compare the Sectoid from the first invasion with the Aquatoid from the second. Press U to read the UFOPaedia entries your scientists have unlocked.',
     'field-guide', 'From the UFO and TFTD sprite libraries. Each specimen is enlarged separately to show its markings.', [
         ('Sectoid', 'Look for the grey skin, large head and narrow shoulders. Two Sectoids can look identical from the ramp even when only one of them can influence minds.'),
         ('Cyberdisc', 'A little flying saucer can be a unit in its own right. The red rim and blue sparks beneath it distinguish the Cyberdisc from the ground around it.'),
         ('Aquatoid', 'Look for the ridge running over the blue head. The narrow shoulders and large eyes recall the Sectoid, even in the shifting light of the seabed.'),
         ('Lobster Man', 'The aquanauts named this six-limbed giant after a lobster. Beneath the shell the research team found a titanium skeleton and eyes protected by hard plastic.'),
     ], 'In UFO, a civilian who gets up after meeting a Chryssalid may be carrying an egg. The X-Piratez Bootypedia tells a different history of Earth.', 'Aliens,Aquatoid,Bootypedia,Chryssalid,Cyberdisc,Lobster Man,Sectoid,UFOPaedia'),
    ('models', 'Sprites and voxel units',
     'In 3D View → Advanced → Experimental, set Voxel units to No for sprites or Yes for three-dimensional models. Follow the outline of the claws and wheels below.',
     'unit-pairs', 'Each pair shows the same unit facing the same way. The Coelacanth is seen from an aquanaut’s eye level.', [
         ('Sprites', 'The game chooses a drawing for each pose and direction. Look at the Krab’s pincers. The artist has left a crescent of space inside each claw.'),
         ('Voxel units', 'Models come from sprite poses. Circle a Krab to see its claws or watch Locusts and Swarmids fly in a cloud. The first models can take a few seconds to appear.'),
         ('On the map', 'For voxel models in 3DIso, enable 3DIso 3D effects as well. The models work at every rotation with either 3DIso art setting. Classic iso keeps its sprites.'),
         ('Hitboxes', 'Realistic hitboxes controls the shape the game tests for a hit. Changing the unit artwork alone leaves this setting untouched.'),
     ], 'Compare the two views from the same spot. Change only Voxel units. F11 controls the map artwork at the original 3DIso angle.', '3DIso,Coelacanth,Hitboxes,Krab,Lobster Man,Locusts,Sprites,Swarmids,TFTD,Turrets,Vehicles,Voxel units,X-Piratez'),
    ('vehicle-views', 'Vehicles and turrets',
     'Which way is the Coelacanth facing? Find the small wheels at the front and the large wheels at the back. The turret can point in a different direction.',
     'vehicle-turn', 'TFTD’s Coelacanth in first person with sprites selected. In the lower pair the hull faces you in both views.', [
         ('Look around', 'Select a nearby soldier and press V. With sprites selected, supported vehicles and turrets use eight eye-level views. Others use the original game or mod sprites.'),
         ('Take the controls', 'Return to the map, select the vehicle and press V again. A vehicle has no hands, so the lower edge of your view is clear. The crosshair and action readout stay on screen.'),
         ('Turn the turret', 'On a vehicle with an independent mount, click TURRET on the top bar. The label shortens to TUR on narrow screens. Turning the view now rotates the mount while the hull keeps its heading.'),
         ('Turn the hull', 'Switch TURRET off to turn the whole vehicle again. Each vehicle remembers its own setting in the save. You can assign a key to Turret only (tanks) under Controls.'),
     ], 'With Turning costs TU enabled, the game charges for the part you turn. In some mods a turret turn costs considerably less than turning the hull.', 'Coelacanth,Controls,Time units,Turning,Turrets,Vehicles'),
    ('preferences', 'Choose your settings',
     'Open Options → 3D View from the main menu or a battle. Settings contains the common choices. Advanced groups individual options. Controls lets you change bindings. Search by a word you remember.',
     '', '', [
         ('Gameplay', 'FAITHFUL stays close to OXCE. Extended+ adds the map camera, aiming aids and kill feed. TACTICUS and XMbl use Clear haze, Full shot info, a Small minimap and soldier readiness.'),
         ('Other presets', 'XMbl enables 3DIso, weather, voxel units and obstacle flashes. F lights the cursor in 3DIso. Render scale starts at 50%. FullQoL adds conveniences. FPS changes movement and aiming.'),
         ('Preview', 'Choose Recommended game options to compare your values with the proposed ones. They include map scales and path costs. Mod-locked settings stay untouched.'),
         ('Apply and undo', 'Apply changes the listed entries. Choose Undo to review the last changes and Restore to reverse them. Later manual edits are preserved. Save with OK or discard edits with Cancel.'),
         ('HUD', 'Edge Scroll and Soldier readiness are on the first settings page. Under Advanced → HUD, Respective uses icons suited to the current view. OXCE or 3D forces one style everywhere.'),
         ('Scroll lists', 'Click a scrollbar arrow for one row or hold it to repeat. Right-click for the end of the list in that direction. Check Controls if a default shortcut does something else.'),
         ('Search', 'Type part of a setting name to narrow the list. Try “blast” to find Blast radius. Clear the search to see its neighbours again.'),
     ], 'Change one option at a time and replay the same save. If you like the result, keep it before trying the next change. Applying a preset can change several options at once.', 'Advanced options,Controls,Edge Scroll,HUD,Presets,Recommended game options,Settings,Undo,XMbl'),
    ('live-feed', 'The live command feed',
     'Under 3D View → Advanced → Cheats, enable Live command feed (debug) to replace the map with four windows. Switch it off to restore the map.',
     'command-feed-tftd.png', 'Olivia King has 64 TU. Her harpoon costs 22 TU for a Snap shot. Find her yellow name below, then check the line past the pillars in her camera above.', [
         ('Squad', 'Select a soldier at upper left. The square expands or restores the current Squad, Inventory or Hit Log tab. INV opens the full inventory.'),
         ('Soldier', 'Click the upper-right view to take control. FEED brings you back. HUD toggles the weapon and ammo strip here and in the enlarged drone.'),
         ('Drone', 'The lower-left camera follows your soldier. Pan to detach it and press FOLLOW to return. ISO gives a colour map with the classic HUD.'),
         ('Rotate the map', '3D cycles through 75%, 50% and classic. Arrows rotate by 90°. The diamond resets the map. Right-click to turn the soldier.'),
         ('Tactical map', 'Use the lower-right view to check the whole squad. Press OK to return from the enlarged map.'),
     ], 'Click the 3DIso drone’s square to enlarge it, then press FREE. Right-drag to turn and tilt, middle-drag to pan and scroll to zoom. Ctrl+scroll changes levels. Restoring the window ends FREE.', '3DIso,Command feed,Drone,FREE,Hit log,HUD,Inventory,Tactical map'),
    ('speed', 'Image quality and frame rate',
     'Resolution and render scale affect the amount of work needed for a frame. The Geoscape and Battlescape scales also affect the size of the interface. Check which setting you are changing.',
     'performance-panel.png', 'In this test, a frame averaged 24.1 ms and the slowest took 27 ms. Compare readings at the same spot in a save.', [
         ('Measure', 'Press F7 once for FPS, twice for details and again to hide it. The line sits below an open inset. MAX is the slowest frame in the sample. A large gap above the average can explain a hitch.'),
         ('Renderer', 'GPU DIRECT presents from the graphics card. GPU READBACK copies the frame to the CPU. Check resolution and actual scale. Render scale has no effect on CPU.'),
         ('GPU detail', 'Medium uses Display at 67% render scale. High uses 100% and adds lighting effects. If motion slows, try Auto or a lower render scale before reducing the interface size.'),
         ('Large battles', 'In X-Piratez’s Chem Town, linked explosions can slow the simulation even at lower resolutions. Leave Instant chain explosions off to spread the work across frames.'),
         ('Steam Deck', 'The launcher targets 1280×800 handheld or 1920×1080 with a Full HD primary display. Restart after docking. Use --handheld or --1080p to force the output.'),
     ], 'On Deck, if F7 shows CPU, choose GPU under Options → 3D VIEW → Settings → Renderer. Confirm with OK, quit and reopen the same Deck shortcut. Look for GPU DIRECT.', 'Display,F7,FPS,Frame time,GPU,Performance,Render scale,Resolution,Steam Deck'),
    ('inside-oxce', 'One battle, three views',
     'Select a soldier on the map. Remember the time units, open a door, then press V. The door stays open and the same soldier has already paid for the action. That is the simplest way to see how OpenXcom3D fits together.',
     'stack', 'An order and the resulting change travel through the same running battle.', [
         ('Original files', 'Your original UFO and TFTD files stay untouched. OpenXcom Extended (OXCE) reads the maps, graphics and sounds. A mod can supply its own assets, rules and scripts. Keep the originals when you upgrade.'),
         ('Shared simulation', 'OXCE maintains the campaign, turn order, units, visibility and map. Its battle code handles pathfinding, action costs, reactions and damage. Changing cameras does not run a second simulation.'),
         ('What is patched', 'OpenXcom3D ships a patched OXCE executable and a matching add-on. The patch connects input, rendering and battle events. Some settings, including falling damage, can change play across views.'),
         ('Saves', 'Save the campaign through the normal game menu. Reopen it with the same game and mods. A saved game contains the state of the campaign, not a copy of the artwork or the mod installation.'),
     ], 'For a reproducible report, name the executable version as well as the active mods. An unmodified OXCE executable will not supply the 3D controls.', 'Engine,Game data,Mods,OpenXcom Extended,OXCE,Saves,Simulation'),
    ('renderer', 'How a tile becomes a room',
     'The same sea floor appears twice below. Compare the edges of the hull and the equipment along the walls. The camera and artwork can change while the floor plan stays put.',
     'compare', 'The same TFTD scene in 3DIso. Original artwork on the left and reconstructed 3D surfaces on the right.', [
         ('Tiles and voxels', 'OXCE builds a map from floors, wall sections and objects. A standard tile spans 16 × 16 × 24 small cells called voxels. A drawing can extend beyond the cells the game treats as solid.'),
         ('Seeing a surface', 'The renderer traces rays through the scene to find the visible surfaces. This is called ray casting. Each face takes its colours from game or mod artwork. Turning the camera can expose the back of a wall.'),
         ('Units', 'With sprites, the game chooses a view for the unit’s facing. With Voxel units, the add-on builds a volume from sprite poses. The model you see and the game’s test for a hit serve different purposes.'),
         ('Two cameras', 'In first person, nearby objects loom large. In 3DIso the camera looks along parallel lines, so a distant tile stays the same size as a near one. Turn the map to compare objects hidden behind walls.'),
         ('Two renderers', 'The CPU can trace the rays itself. With GPU rendering active, a shader on the graphics card does that work in parallel. Press F7 to see which renderer is active. Compare them at the same resolution and scale.'),
     ], 'Try F11 at the original 3DIso angle. If the camera has moved, the first press restores the angle. Press again to compare the artwork.', 'CPU,F11,GPU,Projection,Ray casting,Renderer,Sprites,Tiles,Voxels'),
    ('chem-town', 'When Chem Town lights up',
     'One tank goes up in X-Piratez. For the next few seconds the renderer has to keep up with a changing map. Look past the flash and you can see which parts of the plant have disappeared.',
     'chem-town.png', 'Chain reaction in Chem Town, X-Piratez. The tanks, smoke and buildings change throughout the sequence.', [
         ('The map changes', 'The battle resolves damage to terrain. A wall can turn into rubble and an intact floor can give way. Those changes affect light, visibility and the routes your crew can take.'),
         ('The first flash', 'The game prepares common explosion artwork and smoke earlier. A little more work happens when the view opens, leaving less to load during the first flash.'),
         ('Later blasts', 'The renderer checks whole rows of voxels for exposed surfaces on changed terrain. The game reuses lighting work where possible. It can show more intermediate frames while a long chain unfolds.'),
         ('Try it on Deck', 'Start at 1280 × 800 with Instant chain explosions off. Press F7 until frame time appears. A 16.7 ms frame corresponds to 60 FPS and a 33.3 ms frame to 30 FPS. Watch MAX for a brief stall.'),
     ], 'To report a hitch, keep the save from just before the chain and give the view, render scale, mod version and action that started it.', 'Chain explosions,Chem Town,F7,Frame time,Lighting,Performance,Smoke,X-Piratez'),
    ('handheld', 'Steam Deck',
     'Add play-deck.sh to Steam, or add the AppImage with --steam-deck first in Launch Options. Launch once, then apply OpenXcom3D - Deck in Controller settings → Templates. Leave Controller layout on Auto.',
     '', '', [
         ('Menu / View', 'Menu switches views. Tap View for Escape. Hold View to open the wheel, move the right stick and press A to confirm.'),
         ('Left pad', 'Touch for the wheel, slide to choose and click or press A to confirm. Lifting your finger keeps the selection. Click the centre or press B to cancel.'),
         ('Left stick / L3', 'Walk in first person. In 3DIso, flick left or right for 90° turns, up or down for floors. Centre between steps. Click for FREE and pan.'),
         ('Right pad / stick', 'Point on the map and look around in first person. To pan only with keys, disable Edge Scroll under 3D View → Settings. In FREE the right stick rotates and tilts. R3 resets 3DIso or releases the first-person cursor.'),
         ('R2 / L2', 'Select or right-click on the map. In first person, use R2 for the current action and L2 to zoom. If one pull registers twice, set R2 to Simple Threshold in Steam Input and disable Turbo.'),
         ('A, B, X, Y', 'On the map these select, go back, kneel and open inventory. In first person they jump, kneel, reload and open inventory. A, B, Menu or a trigger skips the intro.'),
         ('D-pad', 'Up and down change floor or height. Left and right rotate 3DIso or select a hand in first person.'),
         ('L1 / R1', 'Previous or next soldier. With the wheel open in first person, resize the inset map.'),
         ('Rear buttons', 'Tap L4 for the full map or hold for the first-person inset. R4 switches the flashlight, L5 night vision and R5 hit history.'),
     ], 'If only the pointer works, check the template on the shortcut you launched. After the first run, the launcher keeps your chosen Geoscape and Battlescape scales.', 'Controller layout,Rear buttons,Steam Deck,Steam Input,Triggers'),
    ('gamepads', 'Gamepads and text entry',
     'For a standard gamepad choose Controller layout → Gamepad. Xbox names come first below, with the PlayStation equivalent second. Steam Controller users can select a Gamepad layout in Steam Input and map the right pad to the right stick.',
     'controller-keyboard.png', 'Choose a text field with the pad to open the mini keyboard. Select a key with a stick or the D-pad.', [
         ('Sticks', 'On the map, point with the left stick and scroll with the right. In first person walk with the left and look with the right. R3 frees the pointer and L3 jumps.'),
         ('A / Cross', 'Select or use the current action. RT / R2 also confirms. B / Circle goes back or kneels in first person. X / Square reloads there. Y / Triangle opens inventory.'),
         ('Switch views', 'Back / Share switches between map and first person. Start / Options opens the menu. The shoulder buttons step through soldiers.'),
         ('Text entry', 'A / Cross types. X / Square deletes the previous character. Y / Triangle changes case. The shoulder buttons move the caret. Choose Done to accept.'),
     ], 'Release the controls after changing screens. Input resumes when the pad returns to neutral. If a stick drifts, raise Controller deadzone under Advanced → Controller.', 'Controller layout,Gamepad,Keyboard,PS4,Steam Controller,Xbox'),
    ('trouble', 'Troubleshooting',
     'Check the game, mod and version on the title screen. Keep a save from just before the problem appears so you can repeat the same steps after changing a setting.',
     '', '', [
         ('No 3D button', 'Check that OpenXcom3D is enabled for the active game. Use the executable that came with it. An ordinary OXCE install alone cannot provide this view.'),
         ('Missing data', 'Check the spelling and case of UFO or TFTD and the folders inside it. A folder nested one level too deep is easy to miss. For a mod, check its required original game and dependencies.'),
         ('No path preview', 'Open Battlescape → Path Preview. Enable Time Units and Energy. The arrows have their own switch. Click the destination again to confirm a previewed path.'),
         ('No wheel', 'Use Shift+Q during your turn with a playable soldier selected. Close other menus first. On Deck, verify the template on the Steam shortcut that actually starts the game.'),
         ('Cannot click', 'C or the middle button releases the first-person cursor. R3 does the same on a controller. Return the sticks and triggers to neutral after changing views.'),
         ('Missing bubbles', 'In TFTD, set Particles to All for the ambient underwater effect. The Effects setting can still show bubbles attached to a tile or a unit.'),
         ('Build ID', 'Here, c5 is the end of the build ID. Two builds can share a suffix. Find the full ID in openxcom.log or with -version.'),
         ('Report a problem', 'Include your platform, mod version, steps and screenshot. For slowdowns, include the detailed F7 line. Check logs for private paths before sharing.'),
     ], 'After a crash, reopen the game and look for the newest openxcom-crash-*.log beside openxcom.log. The game keeps three reports. The full last session is in openxcom.previous.log until you start the game again.', 'Bubbles,Build ID,Crash logs,Game data,Path preview,Reports,Troubleshooting'),
    ('keyboard', 'Keyboard at a glance',
     'The diagram follows a US keyboard with the default bindings. The highlighted keys are a starting set for first person. The two tables after the mouse diagram cover the remaining shortcuts.',
     'keyboard', 'First-person controls. The number row can turn your view towards a numbered contact.', [
         ('Move in teal', 'W and S walk forward and back. A and D step sideways. K kneels or stands. O opens a nearby door. Watch your time units before taking the next step.'),
         ('Look in gold', 'V or F8 switches views. C releases the pointer. F toggles the flashlight and N switches night vision. Press M for the tactical map or Shift+M for the small map.'),
         ('Equipment in red', 'Q opens the left hand and E opens the right. G cycles the active hand. I opens inventory. R requests a reload. Press Shift+Q for the command wheel.'),
         ('Team in blue', 'Tab selects the next soldier. The key immediately above Tab on a US keyboard selects the previous one. Backspace ends the turn. F7 cycles the performance display. F11 resets the 3DIso camera or changes its art.'),
         ('Other layouts', 'On a laptop you may need Fn with a function key. For a different keyboard layout, check the bindings in Options and 3D View → Controls before relying on punctuation keys.'),
     ], 'First try V, C and V again. When you can leave the map, use a panel and return to the same soldier, add the movement keys.', 'Controls,F8,Keyboard,Movement,Shortcuts,Tab'),
    ('mouse', 'Mouse by view',
     'A wheel turn can change the floor, zoom the map or select a different action. Check the current view and whether the pointer is free before you scroll.',
     'mouse', 'First person with mouse look active. A press on the wheel is the middle button.', [
         ('On the map', 'Left-click to select a soldier or give a destination. With path preview enabled, check the cost and click the destination again to confirm. Right-click to cancel a preview or face a tile.'),
         ('In 3DIso', 'With FREE off the wheel changes floors. Ctrl + wheel zooms, Ctrl + right-drag rotates and Ctrl + middle-drag pans. In FREE, omit Ctrl except to change floors.'),
         ('In first person', 'Move the mouse to look. Scroll to choose an action and check its name by the crosshair. Left-click uses it. Right-click cancels a pending selection. Hold the right button to zoom.'),
         ('With a pointer', 'Click the middle button or press C. You can now click the hand menus or other panels without turning. Click the middle button or press C again to resume looking.'),
         ('Steady camera', 'On the map, hold Alt while confirming a shot to keep the camera in place. This helps if following long bursts is uncomfortable.'),
     ], 'Open the wheel with Shift+Q. Move over an action to check its cost and remaining time before committing.', 'Alt,Controls,Cursor,FREE,Mouse,Wheel,Zoom'),
    ('travel-keys', 'Movement and view keys',
     'Default keyboard and mouse controls. Some actions depend on a suit, setting or mod. Use 3D View → Controls to check your own bindings.',
     '', '', [
         ('Map and first person', ''),
         ('V  /  F8', 'Change between the map and the selected soldier.'),
         ('Tab  /  backtick', 'Select the next soldier or the previous one.'),
         ('M  /  Shift+M', 'Open the tactical map or toggle the first-person inset.'),
         ('K  /  I', 'Kneel or stand. Open inventory.'),
         ('Map camera', ''),
         ('Wheel  /  Ctrl+wheel', 'Floor / zoom with FREE off. Zoom / floor with FREE on.'),
         ('Ctrl+drag', 'In 3DIso, right-drag to rotate or middle-drag to pan. With FREE on, omit Ctrl.'),
         ('F11', 'Reset a changed 3DIso camera. At the original view, change art.'),
         ('Apostrophe', 'Hold in 3DIso to see movement range and reserves.'),
         ('First person', ''),
         ('W A S D', 'Walk forward, step left, step back or step right.'),
         ('Keypad 8 2 4 6', 'Take a tile step. Keypad 7 or 9 turns by 45 degrees.'),
         ('Home  /  arrows', 'Look straight ahead or turn and tilt the view.'),
         ('O  /  left Shift+A or D', 'Open a door in reach or lean when Peek or Tilt is enabled.'),
         ('Caps Lock  /  P', 'Toggle sprint or en passant. Either continues past a sighting.'),
         ('Page Up  /  Page Down', 'Change height on a lift, ladder or in flight.'),
         ('B  /  Space  /  comma', 'Toggle suit flight, jump or attempt an emergency climb.'),
     ], 'Safe path starts unbound. Assign a key and hold it while ordering a move on the map to favour stairs, lifts, ramps and ladders over a drop.', 'Climb,Doors,F11,FREE,Jump,Movement,Safe path,Shortcuts,Tab'),
    ('action-keys', 'Actions and interface keys',
     'These are the defaults. The game’s own Controls page holds general shortcuts. The add-on’s Controls page holds the first-person commands.',
     '', '', [
         ('First person', ''),
         ('C  /  middle click', 'Release the cursor or return to mouse look.'),
         ('H  /  ]', 'Toggle the classic panel or cycle the 3D overlay.'),
         ('N  /  Scroll Lock', 'Toggle night vision.'),
         ('F  /  L  /  T', 'Flashlight, squad suit light or a visual flare.'),
         ('Q  /  E  /  G', 'Left menu, right menu or cycle the active hand.'),
         ('Wheel  /  J', 'Cycle the available actions while in mouse look.'),
         ('Z  /  X  /  Y', 'Select Snap, select Aimed or toggle Akimbo.'),
         ('Left click  /  right click', 'Use the selected action or cancel a pending selection.'),
         ('Hold right button', 'Zoom the view. Hold Space as well for the longer zoom.'),
         ('1 to 9  /  0', 'Look towards a numbered contact. Zero is number ten.'),
         ('Battle and game', ''),
         ('Shift+Q', 'Open the command wheel on the map or in first person.'),
         ('Alt', 'Check facing. Hold when confirming to keep the map camera still.'),
         ('Ctrl+H  /  Ctrl+Alt+H', 'Hit history or turn diary.'),
         ('Ctrl+B  /  U', 'Mission briefing on the map or the UFOPaedia.'),
         ('R  /  Backspace', 'Request a reload or end your turn.'),
         ('F5  /  F9  /  F7', 'Quick save, quick load or cycle the frame counter.'),
     ], 'Use the alphabetical index before the gallery. For optional bindings, search the online play guide for the action name.', 'Alt,Ctrl+H,F7,HUD,Quick load,Quick save,Shift+Q,Shortcuts'),
    ('sources', 'Credits and further reading',
     'OpenXcom3D team · b0realis, mumble, tapahob\nSpecial thanks to our testers, Spinx42 and SufferNot. Without them we’d be nowhere.',
     'piratez_earth_orbit.png', 'Earth from orbit in X-Piratez. This view also appears on the cover.', [
         ('Contributors', 'Thanks to MicroProse, the OpenXcom and OpenXcom Extended teams, the mod authors and artists, and the players who sent saves and reports. tapahob contributed the Counter-Strike-style kill feed in pull request #314.'),
         ('The archives', 'The account of the Geneva meeting comes from the UFO Defense manual. The second campaign draws on the Terror from the Deep manual. The creature notes are paraphrased from the two games’ UFOPaedia entries. The Triton logbook line is original to this guide.'),
         ('Field illustrations', 'The campaign pages feature artwork by the original game and mod artists. The unit plates show sprites and voxel models from UFO, TFTD, X-Piratez and TWoTS. The gallery pairs two field captures from each campaign.'),
     ], 'For corrections, give the page number, game version and mod name. The project is at github.com/b0realis/OpenXcom3D.', 'Credits,Kill feed,Lore,OpenXcom Extended,Reports,tapahob'),
]


# The order here also sets the tabs in the printed margin and the chapter directory.
# Two full frames per campaign. Keep the captions under the images on paper and on a phone.
GALLERY = (
    ('gallery-ufo', 'UFO: Enemy Unknown', 'UFO,Airburst,Grenades', (
        ('gpu_street_114.png', 'Last light', 'The street lamps have come on. The white centre line leads straight to a crossing where smoke hides the far pavement.'),
        ('airburst.png', 'Above the rooftops', 'A grenade bursts above a garden fence. With airbursts on in Doom mode, a grenade explodes in mid-air if its fuse runs out before it lands.'),
    )),
    ('gallery-tftd', 'Terror from the Deep', 'TFTD,Chain explosions', (
        ('3diso-rotated-tftd.png', 'Inside an alien sub', 'Rotate the map to look past the near wall. Follow the orange floor panels from the entrance into the central chamber.'),
        ('tftd-wreck.png', 'The wreck', 'One explosion sets off another along the sunken aircraft. The wing gives a sense of how far the chain has travelled.'),
    )),
    ('gallery-piratez', 'X-Piratez', 'X-Piratez,Chem Town,Chryssalid', (
        ('piratez-tanks.png', 'Chem Town', 'Look at the row of tanks behind the steelwork. One hit starts a chain of blasts across the courtyard.'),
        ('piratez-rush.png', 'Too close', 'Two Chryssalids close in across the sand. The muzzle flash lights up the nearer one. Keep an eye on the second.'),
    )),
    ('gallery-xcf', 'The X-Com Files', 'The X-Com Files,Swarmids,Rockets', (
        ('xcf-swarm.png', 'Contact in the corridor', 'The red shapes around the light are Swarmids. In voxel mode you can pick out individual creatures as they spread across the passage.'),
        ('xcf-clearing.png', 'A clearing in the jungle', 'A rocket detonates among the trees. From the map you can see how the canopy breaks up the line of fire.'),
    )),
    ('gallery-twots', 'The World of (Terrifying) Silence', 'TWoTS,Locusts', (
        ('twots-locusts.png', 'Along the seawall', 'Locusts stand out against the grey wall. Each insect casts a tiny silhouette. Try turning the map a quarter turn to see how far the swarm extends.'),
        ('twots-ruins.png', 'The sunken colonnade', 'A squadmate passes close on the left. Look past the muzzle for two more divers among the columns.'),
    )),
)

SECTIONS = (
    ('two-wars', 'Five campaigns'),
    ('setup', 'Getting started'),
    ('soldier-hud', 'Views and movement'),
    ('aim', 'Squad controls'),
    ('seabed', 'Worlds and settings'),
    ('inside-oxce', 'Inside the engine'),
    ('handheld', 'Controllers and support'),
    ('keyboard', 'Reference'),
    ('menu-reference', '3D View options'),
    ('manual-index', 'Indexes'),
    ('gallery-ufo', 'Mission gallery'),
)

# Label centres and the features they point to, measured on the 1280 by 800 captures.
MARKERS = {
    'soldier-hud': [(115, 91, 71, 48), (510, 93, 510, 53), (1128, 491, 1207, 491),
                    (830, 293, 779, 362), (368, 565, 316, 626)],
    'map-view': [(191, 92, 207, 27), (656, 95, 656, 30),
                 (65, 107, 114, 29), (385, 617, 435, 686)],
}

# Magnify small labels for paper and phone readers. All crops use the original captures.
DETAILS = {
    'friendlies': (427, 329, 328, 126, 'The blue question appears above the action readout.'),
    'feedback': (55, 55, 558, 449, 'The skull on the squad strip and the DECEASED card confirm the loss.'),
    'speed': (0, 0, 440, 57, 'FPS, average frame time, MAX, renderer, resolution and scale.'),
    'movement': (371, 0, 156, 40, 'The first four squad numbers. Blue marks time held in reserve, green the amount free to spend.'),
    'wheel': (441, 202, 398, 397, 'The centre shows the highlighted choice before you click.'),
}
LINKS = {
    'two-wars': [('UFO Defense on Steam', 'https://store.steampowered.com/app/7760/XCOM_UFO_Defense/'),
                 ('Original manual', 'https://cdn.akamai.steamstatic.com/steam/apps/7760/manuals/x-com%20ufo%20defense%20manual.pdf#page=13')],
    'deep-war': [('Terror from the Deep on Steam', 'https://store.steampowered.com/app/7650/XCOM_Terror_From_the_Deep/'),
                 ('Original manual', 'https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/7650/manuals/manual_en.pdf')],
    'piratez': [('X-Piratez on mod.io', 'https://mod.io/g/openxcom/m/x-piratez'), ('ModDB', 'https://www.moddb.com/mods/x-piratez')],
    'twots': [('Download TWoTS on mod.io', 'https://mod.io/g/openxcom/m/the-world-of-terrifying-silence')],
    'x-files': [('The X-Com Files on mod.io', 'https://mod.io/g/openxcom/m/the-x-com-files'),
                ('Author’s notes', 'https://github.com/SolariusScorch/XComFiles')],
    'inside-oxce': [('OpenXcom3D source', PROJECT), ('Engine patch', PROJECT + '/blob/main/openxcom3d.patch')],
    'setup': [('Latest downloads', PROJECT + '/releases/latest'), ('Installation guide', SITE + '#install'),
              ('Windows Setup and import', SITE + '#windows-setup')],
    'trouble': [('Issue tracker', PROJECT + '/issues'), ('Play guide', SITE)],
    'sources': [('UFO Defense manual', 'https://cdn.akamai.steamstatic.com/steam/apps/7760/manuals/x-com%20ufo%20defense%20manual.pdf#page=13'),
                ('Terror from the Deep manual', 'https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/7650/manuals/manual_en.pdf'),
                ('Pull request #314', PROJECT + '/pull/314')],
}
NOTES = {'iso-toolbar': 'Back to normal', 'fire-modes': 'Sight colours', 'impact-icons': 'Before the shot',
         'field-icons': 'Damage and artwork', 'iso-panel': 'Hands and weapons', 'blast-preview': 'Before you fire', 'kit': 'Pairing weapons', 'preferences': 'Trying a preset', 'live-feed': 'Free camera', 'setup': 'Installation warning', 'twots': 'Campaign saves', 'two-wars': 'Where to begin', 'movement': 'Controls', 'friendlies': 'Limit of the warning',
         'field-files': 'From the archives', 'handheld': 'Steam Input', 'seabed': 'Triton logbook  /  Fiction', 'trouble': 'Crash logs',
         'travel-keys': 'Optional binding', 'action-keys': 'More shortcuts', 'sources': 'Correspondence',
         'profiles': 'Missing campaign?', 'campaign-loop': 'Back at base', 'speed': 'Reporting a slowdown',
         'map-view': 'Check the floor', 'first-turn': 'Practice run', 'vehicle-views': 'Time units',
         'models': 'Try both views'}


# The Deck reverses the two menu shortcuts used on standard gamepads.
DECK_GUIDE = """<svg class="deck-guide" role="img" aria-label="View on the left opens the menu. Menu on the right switches views. The left pad opens the wheel and the right pad points or looks." viewBox="0 0 760 145">
<rect x="200" y="6" width="360" height="132" rx="38" fill="#152339"/>
<rect x="269" y="14" width="222" height="116" rx="4" fill="#30465d"/>
<rect x="276" y="19" width="208" height="106" rx="3" fill="#091827"/>
<g fill="#ffbd5b"><rect x="243" y="14" width="17" height="9" rx="4"/><rect x="500" y="14" width="17" height="9" rx="4"/></g>
<g fill="#39556c" stroke="#7990a5" stroke-width="2"><circle cx="242" cy="50" r="13"/><circle cx="518" cy="50" r="13"/></g>
<path d="M288 73h184 M380 26v91" stroke="#325868"/><circle cx="380" cy="73" r="24" fill="none" stroke="#5ebfc5" stroke-width="2"/>
<path d="M367 73h26 M380 60v26" stroke="#ffbd5b" stroke-width="2"/>
<g fill="#194e61" stroke="#64d8d1" stroke-width="2"><rect x="224" y="73" width="34" height="34" rx="5"/><rect x="502" y="73" width="34" height="34" rx="5"/></g>
<path d="M164 18h86 M596 18h-86" stroke="#e5a749" stroke-width="2"/>
<path d="M164 90h68 M596 90h-68" stroke="#37a9ae" stroke-width="2"/>
<g fill="currentColor" font-family="Arial,sans-serif" font-size="21">
<g font-weight="bold"><text x="0" y="25">View</text><text x="0" y="96">Left pad</text>
<text x="610" y="25">Menu</text><text x="610" y="96">Right pad</text></g>
<text x="0" y="52">Escape</text><text x="0" y="123">Wheel</text>
<text x="610" y="52">Switch views</text><text x="610" y="123">Point or look</text></g></svg>"""


# Keep control diagrams as vectors so the labels survive printing and zooming.
def keyboard_diagram():
    # Key widths are expressed in units of one letter key.
    rows = [
        [('Esc', 1.5)] + [(f'F{i}', 1.125) for i in range(1, 13)],
        [(k, 1) for k in '`1234567890-='] + [('Backspace', 2)],
        [('Tab', 1.5)] + [(k, 1) for k in 'QWERTYUIOP[]'] + [('\\', 1.5)],
        [('Caps', 1.75)] + [(k, 1) for k in "ASDFGHJKL;'"] + [('Enter', 2.25)],
        [('Shift', 2.25)] + [(k, 1) for k in 'ZXCVBNM,./'] + [('Shift', 2.75)],
        [('Ctrl', 1.5), ('Sys', 1.25), ('Alt', 1.25), ('Space', 7), ('Alt', 1.25),
         ('Sys', 1.25), ('Ctrl', 1.5)],
    ]
    groups = [("WASDKO", '#71e2ce'), ("VCFNM", '#ffd071'), ("QEIGR", '#ffa79a'),
              (('Tab', '`', 'Backspace', 'F7', 'F11'), '#94c8ff')]
    colors = {k: color for keys, color in groups for k in keys}
    colors['F8'] = '#ffd071'
    caps = []
    for i, row in enumerate(rows):
        x, y = 16, 16 + i * 48 + (8 if i else 0)
        for key, units in row:
            width = units * 60 - 5
            size = 17 if len(key) > 3 else 21
            fg = '#0a1d31' if key in colors else '#d3dfeb'
            caps.append(f'<rect x="{x}" y="{y}" width="{width}" height="43" rx="6" fill="{colors.get(key, "#2a4057")}"/>'
                        f'<text x="{x+width/2}" y="{y+28}" fill="{fg}" font-size="{size}">{escape(key)}</text>')
            x += units * 60
    return ('<svg viewBox="0 0 927 323" role="img" aria-label="US keyboard. Teal movement, gold view, red equipment and blue squad and display keys.">'
            '<rect width="927" height="323" rx="12" fill="#0b1c30"/>'
            '<g font-family="Arial, sans-serif" font-weight="bold" text-anchor="middle">' + ''.join(caps) + '</g></svg>')


MOUSE = """<svg role="img" aria-label="Left button uses the action. Hold right to zoom. Roll to select an action, press the wheel for the pointer." viewBox="0 0 760 310">
<rect width="760" height="310" rx="10" fill="#0b1c30"/>
<path d="M380 0v34" stroke="#647f9a" stroke-width="5"/>
<rect x="295" y="30" width="170" height="250" rx="83" fill="#233e56" stroke="#8aa7bd" stroke-width="2"/>
<path d="M299 138v-26q0-76 78-78v104Z" fill="#71e2ce"/>
<path d="M461 138v-26q0-76-78-78v104Z" fill="#ffd071"/>
<rect x="362" y="63" width="36" height="76" rx="18" fill="#12263c"/>
<rect x="370" y="71" width="20" height="58" rx="10" fill="#a9d8ff"/>
<path d="M373 85h14m-14 8h14m-14 8h14m-14 8h14m-14 8h14" stroke="#33506a" stroke-width="3"/>
<g fill="none" stroke-width="2">
<path d="M205 66h66l39 26h25" stroke="#71e2ce"/><path d="M555 66h-66l-39 26h-25" stroke="#ffd071"/>
<path d="M205 209h85l90-92M555 209h-85l-90-92" stroke="#a9d8ff"/></g>
<g fill="#0b1c30"><circle cx="335" cy="92" r="5"/><circle cx="425" cy="92" r="5"/><circle cx="380" cy="117" r="5"/></g>
<g font-family="Arial,sans-serif" font-size="21" fill="white">
<g font-weight="bold"><text x="27" y="73" fill="#71e2ce">Left click</text><text x="568" y="73" fill="#ffd071">Hold right</text>
<text x="27" y="216" fill="#a9d8ff">Roll wheel</text><text x="568" y="216" fill="#a9d8ff">Press wheel</text></g>
<text x="27" y="103">Use action</text><text x="568" y="103">Zoom</text>
<text x="27" y="246">Select action</text><text x="568" y="246">Free pointer</text></g></svg>"""


def engine_diagram():
    layers = [('01', 'Original data + mods', 'Terrain, artwork, rules and scripts', '#94c8ff'),
              ('02', 'OXCE battle', 'Units, time, sight and terrain changes', '#71e2ce'),
              ('03', 'OpenXcom3D', 'Input and views of the same battle', '#ffd071')]
    parts = ['<svg role="img" aria-label="The game data feeds one OXCE battle. The views show its state and send orders back." viewBox="0 0 800 272">',
             '<rect width="800" height="272" rx="10" fill="#0b1c30"/>']
    for i, (n, name, text, color) in enumerate(layers):
        parts.append(f'<g transform="translate(24 {18+i*86})" font-family="Arial,sans-serif">'
                     f'<rect width="752" height="64" rx="5" fill="#20354b"/>'
                     f'<path d="M0 0v64" stroke="{color}" stroke-width="6"/>'
                     f'<text x="15" y="40" fill="{color}" font-family="monospace" font-size="21">{n}</text>'
                     f'<text x="65" y="40" fill="{color}" font-size="22" font-weight="bold">{name}</text>'
                     f'<text x="334" y="40" fill="white" font-size="21">{text}</text></g>')
    return ''.join(parts) + '<path d="M389 88h22l-11 11zM373 174h22l-11 11zM405 185h22l-11-11z" fill="#a4bdce"/></svg>'


CAMPAIGNS = {
    'two-wars': ('1999', 'Earth', 'MicroProse  /  1994'),
    'deep-war': ('2040', 'The oceans', 'MicroProse  /  1995'),
    'piratez': ('2601', 'Occupied Earth', 'UFO mod  /  X-Piratez'),
    'twots': ('TWoTS', 'Terror from the Deep', 'Nord  /  Version 2.8'),
    'x-files': ('1996', 'Global Investigation Bureau', 'UFO mod  /  The X-Com Files'),
}


def unit_figure(key, caption):
    """Use one field frame per specimen and matching facings for both display modes."""
    def frame(name, description=''):
        return f'<img src="img/guide/units/{name}.png" alt="{escape(description)}">'

    if key == 'field-files':
        species = [('sectoid', 'Sectoid', 'UFO'), ('cyberdisc', 'Cyberdisc', 'UFO'),
                   ('aquatoid', 'Aquatoid', 'TFTD'), ('lobster', 'Lobster Man', 'TFTD')]
        panels = ''.join(
            f'<div><b>{label}</b><small>{game}</small>{frame(name + "-sprite", label + " sprite")}</div>'
            for name, label, game in species)
        art = f'<div class="specimens">{panels}</div>'
    elif key == 'models':
        # Vehicle frame 1 is the same quarter view used in the eight-angle plate.
        pairs = [('Lobster Man', 'TFTD', 'lobster-sprite', 'lobster-voxel'),
                 ('Krab', 'X-Piratez', 'krab-sprite', 'krab-voxel'),
                 ('Coelacanth', 'TFTD', 'coelacanth-1', 'coelacanth-voxel')]
        rows = ''.join(
            f'<div>{frame(sprite, label+" sprite")}<b>{label}<small>{game}</small></b>'
            f'{frame(voxel, label+" voxel model")}</div>'
            for label, game, sprite, voxel in pairs)
        art = ('<div class="pairs"><div class="mode-labels"><b>Sprites</b><span>Unit</span>'
               f'<b>Voxels</b></div>{rows}</div>')
    else:
        views = [('Front', 0), ('Front quarter', 1), ('Side', 2), ('Rear quarter', 3),
                 ('Rear', 4), ('Rear quarter', 5), ('Side', 6), ('Front quarter', 7)]
        angles = ''.join(f'<div>{frame(f"coelacanth-{i}", label+" view")}<b>{label}</b></div>'
                         for label, i in views)
        art = (f'<div class="turns">{angles}</div><div class="mount">'
               f'{frame("coelacanth-0", "Turret facing forward")}<b>Fixed hull<small>Turret turns 90°</small></b>'
               f'{frame("coelacanth-turret", "Turret facing sideways")}</div>')
    return f'<figure class="unit-plate">{art}<figcaption>{escape(caption)}</figcaption></figure>'


def enlargement(photo, x, y, w, h, alt, width=1280):
    """Show a detail of a source frame without storing a second image."""
    return (f'<div class="enlargement" style="aspect-ratio:{w}/{h}">'
            f'<img src="img/guide/{photo}" alt="{escape(alt)}" '
            f'style="width:{100*width/w:.4f}%;left:{-100*x/w:.4f}%;top:{-100*y/h:.4f}%"></div>')


def illustration(key, photo, caption):
    if photo == 'blast-comparison':
        plates = ''.join(
            f'<div><b>{mode}</b>{enlargement("blast-" + mode.lower() + ".png", 520, 257, 440, 270, alt)}</div>'
            for mode, alt in [('Ring', 'The orange line on the seabed passes behind the aquanaut.'),
                              ('Bubble', 'A translucent dome covers the same area and intersects the divers.')])
        hint = enlargement('free-cursor.png', 440, 298, 400, 138, 'Blue cursor reminder and yellow blast warning')
        return (f'<figure class="blast-plate"><div class="art-pair">{plates}</div>'
                f'<figcaption>{escape(caption)}</figcaption></figure>'
                f'<figure class="instrument">{hint}<figcaption><b>Training display</b> The triangle warns that '
                'you are inside the predicted blast. The blue text means the cursor is free. Press C to look '
                'around or F8 to return to the map.</figcaption></figure>')
    if key == 'trouble':
        version = enlargement('build-id.png', 450, 265, 400, 92, 'Version and two-character build code on the main menu')
        return (f'<figure class="instrument">{version}<figcaption><b>Build identification</b>'
                'Include both the version number and the last two characters shown beside it when reporting a problem.'
                '</figcaption></figure>')
    if photo in ('field-guide', 'unit-pairs', 'vehicle-turn'):
        return unit_figure(key, caption)
    if key in CAMPAIGNS:
        year, place, source = CAMPAIGNS[key]
        art = f'<img src="img/guide/{photo}" alt="{escape(caption)}">'
        timeline = f'<div class="timeline"><b>{year}</b><span>{place}</span><span>{source}</span></div>'
        if key == 'twots':
            cover = '<img src="img/guide/twots-campaign.jpg" alt="The World of Terrifying Silence campaign artwork">'
            return (f'<figure class="campaign"><div class="dive">{cover}{timeline}</div>{art}'
                    f'<figcaption>{escape(caption)}</figcaption></figure>')
        return (f'<figure class="campaign"><div class="insignia">{art}</div>{timeline}'
                f'<figcaption>{escape(caption)}</figcaption></figure>')
    if photo in ('keyboard', 'mouse', 'stack'):
        art = {'keyboard': keyboard_diagram, 'mouse': lambda: MOUSE, 'stack': engine_diagram}[photo]()
        return f'<figure class="schematic">{art}<figcaption>{escape(caption)}</figcaption></figure>'
    if photo == 'panel-strip':
        bar = enlargement('readiness-3diso.png', 320, 688, 640, 112, 'Seven pairs between the hands')
        return f'<figure>{bar}<figcaption>{escape(caption)}</figcaption></figure>'
    if photo == 'marker-pair':
        enemies = enlargement('enemy_markers_112.png', 10, 78, 440, 190, 'Red, green and yellow contacts', 640)
        squad = enlargement('wounded_markers_112.png', 74, 61, 440, 190, 'Purple and blue squad markers', 640)
        return (f'<figure><div class="art-pair">{enemies}{squad}</div>'
                f'<figcaption>{escape(caption)}</figcaption></figure>')
    if photo == 'minimaps':
        return ('<figure><div class="art-pair"><img src="img/guide/minimap-isometric.png" alt="Isometric, showing raised walls and a diagonal corridor">'
                '<img src="img/guide/minimap-top-down.png" alt="Top down, showing the same rooms on a flat grid"></div>'
                f'<figcaption>{escape(caption)}</figcaption></figure>')
    if photo == 'compare':
        return ('<figure><div class="art-pair"><img src="img/guide/3diso-original-art-tftd.png" alt="Original isometric artwork">'
                '<img src="img/guide/3diso-3d-art-tftd.png" alt="Reconstructed 3D surfaces"></div>'
                f'<figcaption>{escape(caption)}</figcaption></figure>')
    if key == 'handheld':
        return DECK_GUIDE
    if not photo:
        return ''
    path = f'img/guide/{photo}' if not photo.startswith('../') else 'img/' + photo[3:]
    marks = ''
    if key in MARKERS:
        symbols = []
        for i, (x, y, tx, ty) in enumerate(MARKERS[key], 1):
            symbols.append(f'<path d="M{x} {y}L{tx} {ty}"/><circle cx="{x}" cy="{y}" r="23"/>'
                           f'<text x="{x}" y="{y+10}">{i}</text>')
        marks = '<svg aria-hidden="true" viewBox="0 0 1280 800">' + ''.join(symbols) + '</svg>'
    detail = ''
    if key in DETAILS:
        detail = (f'<div class="detail">{enlargement(photo, *DETAILS[key])}'
                  f'<span>{escape(DETAILS[key][-1])}</span></div>')
    return (f'<figure class="{"with-detail" if detail else "scene"}">'
            f'<div class="picture"><img src="{path}" alt="{escape(caption)}">{marks}</div>'
            f'{detail}<figcaption>{escape(caption)}</figcaption></figure>')


# The classic panel has seven pairs of actions and a separate reserve strip.
PANEL = [(421 + i*64, 689, 54, 61) for i in range(7)] + [(427, 754, 103, 44)]

# Crops use the original game captures, including the small status bars under the squad.
TOOLBAR = (
    (0, 0, 46, 26), (48, 0, 44, 26), (94, 0, 44, 26), (140, 0, 44, 26),
    (186, 0, 58, 26), (352, 0, 20, 26), (374, 0, 74, 38),
    (1190, 29, 86, 98), (1218, 0, 62, 26),
)

# 3D-style casualty masks from FirstPersonHudIcons.h, on the dark HUD background.
CASUALTY_SIGNS = (
    ('#f06e14', ('..#..', '.##..', '.###.', '##+##', '#+++#', '#+++#', '.###.')),
    ('#d71919', ('..#..', '..#..', '.###.', '.###.', '#####', '#####', '.###.')),
    ('#faf078', ('...##', '..##.', '.##..', '#####', '..##.', '.##..', '##...')),
    ('#aacdff', ('####...', '..#....', '.#.....', '####...', '....###', '.....#.', '....###')),
)


def symbol(key, row):
    """The adjacent term names the icon, so screen readers can skip the artwork."""
    if key in ('iso-toolbar', 'iso-panel'):
        crop = (TOOLBAR if key == 'iso-toolbar' else PANEL)[row]
        art = enlargement('readiness-3diso.png', *crop, '')
        return f'<div class="symbol"><div style="width:{min(100, 88*crop[2]/crop[3])}%">{art}</div></div>'
    if key in ('fire-modes', 'impact-icons'):
        cell = row + (8 if key == 'impact-icons' else 0)
        art = enlargement('crosshairs_111.png', cell*128+4, 25, 120, 120, '', width=1536)
        return f'<div class="symbol">{art}</div>'
    if key == 'field-icons' and row >= 2:
        color, mask = CASUALTY_SIGNS[row-2]
        pixels = ''.join(f'<path fill="{color if px == "#" else "#ffe150"}" d="M{x} {y}h1v1h-1z"/>'
                         for y, line in enumerate(mask) for x, px in enumerate(line) if px != '.')
        return (f'<svg class="symbol" viewBox="0 0 {len(mask[0])} 7" '
                f'shape-rendering="crispEdges" aria-hidden="true">{pixels}</svg>')
    return ''


def menu_overview(start):
    screen = enlargement('3d-view-settings.png', 320, 200, 640, 400, 'TFTD with 3D View open on Settings')
    pages = ''.join(f'<a href="#{key}"><span>{page}</span>{escape(title)}</a>'
                    for page, (key, _, title, *_) in enumerate(SHEETS, start))
    return f'''<div class="bookline">Options<span>Menu guide</span></div>
<h2>Inside 3D View</h2>
<p class="book-lead">Choose Options → 3D VIEW from the main menu, or press Esc in battle and open Options. Start typing to search across the tabs. Clear the text or press Esc to return.</p>
<figure>{screen}<figcaption>A custom TFTD setup. Hover over a row to read its help at the bottom.</figcaption></figure>
<dl>
<div><dt>Settings</dt><dd>Left-click to toggle or advance a value. Right-click to step back. Gameplay and Graphics detail each change a group of settings. Choose OK to keep your changes.</dd></div>
<div><dt>Controls</dt><dd>Click an action, then press a key. Esc cancels the assignment. Right-click to clear it. Reusing a key can unbind its previous action.</dd></div>
<div><dt>Advanced</dt><dd>Scroll or click the scrollbar arrows for more rows. The pages below follow the game’s sections. Defaults are shown in bold. Your preset can override them.</dd></div>
</dl>
<nav class="menu-pages" aria-label="Settings by section">{pages}</nav>'''


def option_page(sheet, values):
    _, section, title, lead, exercise, rows = sheet
    tab = section if section == 'Settings' else f'Advanced / {section}'
    yield (f'<div class="bookline"><a href="#menu-reference">{escape(tab)}</a><span><a href="#option-index">Settings A–Z</a></span></div>'
           f'<h2>{escape(title)}</h2><p class="book-lead">{escape(lead)}</p>')
    if section == 'Sound':
        example = enlargement('damage_numbers_112.png', 52, 65, 536, 177, 'Damage after a Gauss rifle shot', 640)
        yield (f'<figure>{example}<figcaption>Pair Hit, kill and swing sounds with Damage numbers. '
               'The hit here reduces health and armour and adds stun.</figcaption></figure>')
    yield '<dl>'
    for label, description in rows:
        default, choices = values[label]
        parts = choices.split(' / ')
        options = ' / '.join(f'<b>{escape(c)}</b>' if c == default else escape(c) for c in parts)
        if default not in parts:
            options += f' &nbsp;·&nbsp; Default <b>{escape(default)}</b>'
        shortcut = '<small>Also on Settings</small>' if label in SHORTCUTS else ''
        yield (f'<div><dt>{escape(label)}{shortcut}</dt><dd><div class="choices">{options}</div>'
               f'{escape(description)}</dd></div>')
    yield f'</dl><aside class="book-note"><strong>In the field</strong>{escape(exercise)}</aside>'


def index_rows(index):
    for term, links in sorted(index.items(), key=lambda pair: pair[0].casefold()):
        numbers = ' &nbsp; '.join(f'<a href="#{key}" aria-label="{escape(term)}, page {n}">{n}</a>' for n, key in links)
        yield f'<div><span>{escape(term)}</span><b>{numbers}</b></div>'


def manual(settings):
    entries = [(key, title) for key, title, *_ in CHAPTERS]
    menu_number = len(entries) + 1
    entries.append(('menu-reference', 'Inside 3D View'))
    entries.extend((key, title) for key, _, title, *_ in SHEETS)
    index_number = len(entries) + 1
    entries.extend([('manual-index', 'Subject index A–K'), ('manual-index-l', 'Subject index L–Z'),
                    ('option-index', 'Settings A–Z')])
    gallery_number = len(entries) + 1
    entries.extend((key, title) for key, title, *_ in GALLERY)
    index = {}

    def add_terms(terms, num, key):
        for term in terms.split(','):
            index.setdefault(term, []).append((num+2, key))

    # The unnumbered back cover follows the last gallery page.
    page_count = len(entries) + 3
    parts = ['<section id="manual" class="gutter" aria-label="Player manual"><div class="col">']

    def folio(number):
        return (f'<div class="folio"><a href="#manual-contents">Oxce3D &nbsp; / &nbsp; Contents</a>'
                f'<span>Player manual &nbsp; / &nbsp; 1.21</span><strong>{number:02}</strong></div>')

    parts.append(f'''<div class="sheet cover">
<div class="cover-rail"><span>OpenXcom Extended</span><b>Field edition &nbsp; / &nbsp; 1.21</b></div>
<div class="cover-title"><div><div class="mast">OpenXcom<span>3D</span></div>
<div class="cover-sub">Player manual</div></div>
<img src="img/logo/openxcom3d_logo.png" alt="OpenXcom3D yellow alien emblem"></div>
<div class="cover-scene"><img src="img/guide/piratez_earth_orbit.png" alt="The blue curve of Earth beneath a star field in X-Piratez">
<svg viewBox="0 0 760 510" aria-hidden="true">
<path d="M-50 434Q320 95 817 290" stroke="#81e9df" fill="none" stroke-width="1.5" stroke-dasharray="6 6"/>
<g transform="translate(504 223)" stroke="#ffbf52" fill="none" stroke-width="2">
<circle r="28"/><circle r="6" fill="#ffbf52"/>
<path d="M-41 0h24M17 0h24M0-41v24M0 17v24M23-20l36-36h98"/></g>
<text x="566" y="156" fill="#ffcf77" font-size="16" font-family="monospace">CONTACT 01</text>
</svg></div>
<div class="cover-bottom"><div><b>UFO: Enemy Unknown</b><br>Terror from the Deep</div>
<div><b>X-Piratez · The X-Com Files</b><br>The World of (Terrifying) Silence</div></div>
<div class="cover-platforms">Linux &nbsp; / &nbsp; Windows &nbsp; / &nbsp; macOS &nbsp; / &nbsp; Steam Deck</div>
</div>''')
    parts.append(f'''<div class="sheet directory" id="manual-contents">
<div class="bookline">OpenXcom3D <span>Player manual &nbsp; / &nbsp; 1.21</span></div>
<h2>Contents</h2>
<p class="book-lead">Oxce3D is the official short name for OpenXcom3D. Start with <a href="#first-setup">Before your first battle</a>, then try <a href="#first-turn">Your first turn</a>. Find a symbol under Squad controls or look up an option in <a href="#option-index">Settings A–Z</a>.</p>
<div class="book-actions"><a class="pdf-link" href="{PDF}">Download PDF · {page_count} pages</a>
<a href="#manual-index">Index A–K</a><a href="#manual-index-l">Index L–Z</a><a href="#option-index">Settings A–Z</a><a href="#keys">All keys</a><a href="#settings">All settings</a></div>
<div class="contents">''')
    sections = {key: (n, name) for n, (key, name) in enumerate(SECTIONS, 1)}
    for num, (key, title) in enumerate(entries, 1):
        if key in sections:
            if num > 1:
                parts.append('</div>')
            n, name = sections[key]
            parts.append(f'<div class="contents-group group-{n}"><h3>{name}</h3>')
        # The printed directory lists the overview, which links to all 18 detailed pages.
        cls = ' class="lookup"' if menu_number < num < index_number else ''
        parts.append(f'<a{cls} href="#{key}"><span>{num+2:02}</span>{escape(title)}</a>')
    parts.append(f'</div></div>{folio(2)}</div>')

    def navigation(num):
        def link(i, label):
            return f'<a href="#{entries[i-1][0]}">{label}</a>'
        prev = link(num-1, '← Previous') if num > 1 else link(index_number, 'A–Z index')
        nxt = link(num+1, 'Next →') if num < len(entries) else '<a href="#first-turn">First turn →</a>'
        return f'<nav class="page-links">{prev}<a href="#manual">Contents</a>{nxt}</nav>'

    for num, (key, title, lead, photo, caption, rows, tip, terms) in enumerate(CHAPTERS, 1):
        add_terms(terms, num, key)
        if key in sections:
            n, name = sections[key]
        kind = 'key-table' if key in ('travel-keys', 'action-keys') else 'illustrated' if photo else 'text-page'
        marked = ' numbered' if key in MARKERS or key == 'first-turn' else ''
        parts.append(f'''<article class="sheet chapter group-{n} {kind}{marked}" id="{key}">
<div class="bookline">{name}<span>Chapter &nbsp; {num:02}</span></div>
<h2>{escape(title)}</h2><p class="book-lead">{'<br>'.join(map(escape, lead.splitlines()))}</p>''')
        parts.append(illustration(key, photo, caption))
        symbols = key in ('iso-panel', 'iso-toolbar', 'fire-modes', 'impact-icons', 'field-icons')
        parts.append('<dl class="symbol-table">' if symbols else '<dl>')
        for row, (label, description) in enumerate(rows):
            if description:
                parts.append(f'<div><dt>{symbol(key, row)}{escape(label)}</dt><dd>{escape(description)}</dd></div>')
            else:
                parts.append(f'<div class="key-group"><dt>{symbol(key, row)}{escape(label)}</dt><dd></dd></div>')
        parts.append(f'</dl><aside class="book-note"><strong>{NOTES.get(key,"Field note")}</strong> {escape(tip)}</aside>')
        if key in LINKS:
            links = ' '.join(f'<a href="{url}">{label}</a>' for label, url in LINKS[key])
            parts.append(f'<div class="book-links">{links}</div>')
        parts.append(f'{navigation(num)}{folio(num+2)}</article>')

    add_terms('3D View,Settings,Options', menu_number, 'menu-reference')
    parts.append('<article class="sheet chapter group-9" id="menu-reference">')
    parts.append(menu_overview(menu_number+3))
    parts.append(f'{navigation(menu_number)}{folio(menu_number+2)}</article>')

    values = {label: (default, choices) for _, rows in settings for label, default, choices, *_ in rows}
    option_index = {}
    for num, sheet in enumerate(SHEETS, menu_number+1):
        key, _, _, _, _, rows = sheet
        option_index.update({label: [(num+2, key)] for label, _ in rows})
        parts.append(f'<article class="sheet chapter group-9 option-sheet" id="{key}">')
        parts.extend(option_page(sheet, values))
        parts.append(f'{navigation(num)}{folio(num+2)}</article>')

    for num, (key, _, terms, _) in enumerate(GALLERY, gallery_number):
        add_terms(terms, num, key)

    for num, data, lead in [
        (index_number, {k: v for k, v in index.items() if k.casefold() < 'l'},
         'Select a page number to open the chapter. For menu options, see Settings A–Z.'),
        (index_number+1, {k: v for k, v in index.items() if k.casefold() >= 'l'},
         'Select a page number to open the chapter. The settings index follows.'),
        (index_number+2, option_index, 'Find an option by its in-game name. Select its page for the choices and default.'),
    ]:
        key, title = entries[num-1]
        parts.append(f'<article class="sheet chapter group-8" id="{key}">'
                     f'<div class="bookline">Reference <span>A–Z</span></div><h2>{title}</h2>'
                     f'<p class="book-lead">{lead}</p><div class="alphabet">')
        parts.extend(index_rows(data))
        parts.append(f'</div>{navigation(num)}{folio(num+2)}</article>')

    for i, (key, title, _, frames) in enumerate(GALLERY, 1):
        num = gallery_number + i - 1
        parts.append(f'<article class="sheet chapter gallery-sheet" id="{key}">'
                     f'<div class="bookline">Mission gallery<span>{i:02} / {len(GALLERY):02}</span></div>'
                     f'<h2>{escape(title)}</h2>')
        for file, label, caption in frames:
            parts.append(f'<figure><img src="img/guide/{file}" alt="{escape(label)}">'
                         f'<figcaption><b>{escape(label)}</b> {escape(caption)}</figcaption></figure>')
        parts.append(f'{navigation(num)}{folio(num+2)}</article>')
    parts.append('<div class="sheet cover back-cover"><img src="img/logo/openxcom3d_logo.png" '
                 'alt="OpenXcom3D"></div></div></section>')
    return '\n'.join(parts)
