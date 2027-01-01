# Changes

These changes were made to the original game.

MechCommander Redux plays like MechCommander Gold: the game logic is rebuilt function by function, and unit stats,
damage, AI and mission scripts behave as they did in 1999. What changed is the layer underneath (graphics, sound,
input, networking and files), plus fixes for bugs in the original that could crash the game or corrupt its memory.
Bugs that have an impact on how the game *plays* may remain in the game, and are listed under [Known Issues](#known-issues).

Lines marked **Redux HD** are in Redux HD only, not in MechCommander Redux. Redux HD's HD pack and the options it
adds are in the [README](README.md#what-redux-hd-adds).

## Table of Contents

- [Changes](#changes)
  - [Table of Contents](#table-of-contents)
  - [Changes](#changes-1)
    - [Platform](#platform)
    - [Display](#display)
    - [Mouse](#mouse)
    - [Keyboard](#keyboard)
    - [Sound](#sound)
    - [Multiplayer](#multiplayer)
    - [Files and Saves](#files-and-saves)
    - [Mission Editor](#mission-editor)
  - [Bug Fixes](#bug-fixes)
    - [Crashes and Hangs](#crashes-and-hangs)
    - [Combat](#combat)
    - [Logistics and Menus](#logistics-and-menus)
    - [Mission Scripts](#mission-scripts)
    - [Multiplayer Fixes](#multiplayer-fixes)
    - [Graphics and Text](#graphics-and-text)
    - [Mission Editor Fixes](#mission-editor-fixes)
  - [Known Issues](#known-issues)
    - [Turrets](#turrets)
    - [Units and Combat](#units-and-combat)
    - [AI and Pathfinding](#ai-and-pathfinding)
    - [Logistics and Menus](#logistics-and-menus-1)
    - [Interface](#interface)
    - [Sound Issues](#sound-issues)
    - [Multiplayer Issues](#multiplayer-issues)
    - [Mission Scripts (Modding)](#mission-scripts-modding)
    - [Mission Editor Issues](#mission-editor-issues)
    - [HD Lighting](#hd-lighting)

---

## Changes

### Platform

- Rebuilt as a native 64-bit program. DirectDraw, DirectSound, DirectPlay and the Smacker DLL are replaced by SDL3 and
  a built-in Smacker video decoder.
- Runs on Windows, and on Macs with Apple silicon as `MechCommander Redux.app`. **Redux HD** can be built for Linux too
  ([BUILDING.md](BUILDING.md#compiling-on-linux)), but no Linux version is released yet.
- **Redux HD.** `-benchmark` measures how smoothly the game runs: it plays a staged battle in mission 16's canyon and
  sweeps the camera round the map, the same on every computer, then quits, adding its result to `benchmarks.txt` in
  the saves folder (the slowest frames first). Words after it pick the weather, the time of day or the original's look
  (`-benchmark rain,night`).
- **Redux HD.** On a Windows PC drawing without its graphics card, a mission stays smooth beside a program that keeps
  the processor busy, such as OBS streaming it. Windows gave the game's core to the other program for 15-20 ms at a
  time; the threads that draw the mission now run a step above it while the game is in front, with VSync off too.
- **Redux HD.** ALT+L starts a frame log, in the menus or a battle, and ALT+L again stops it, or it ends by itself after
  5 minutes. It records how long each frame took and why; its time shows at the top of the window while it runs. The
  logs are kept in the saves folder's `frame logs` (Preferences' Display section opens it), and while anonymous reports
  are on each is sent with them once the battle is over.

### Display

- **Redux HD.** Preferences can turn VSync off, in a mission too. Without it a frame a little late shows at once, not a
  whole refresh later, but the picture can tear. The game then draws a few more frames a second than the screen shows.
- **Redux HD.** VSync is on to begin with on a PC that shows the game through Direct3D 9 too. 0.9.6 turned it off there
  once, and the view jumped as it panned; it goes on again by itself, and turned off in Preferences it stays off.
- **Redux HD.** Battle resolution, in Preferences, draws the battlefield at fewer pixels on a slow graphics card, for
  more frames a second and a softer picture. It offers sizes of your screen's own shape, 1440 lines to 720; the same
  part of the map shows, and the interface, its text and the menus stay as sharp as ever. Native is the default.
- Missions render at your window's resolution (640x480 minimum) and follow the window live when it is resized. The
  `Resolution` setting in `PREFS.CFG` is no longer used, and the fan resolution patches aren't needed.
- The terrain is built far enough to cover large screens. The original's terrain was sized for 640x480, so at higher
  resolutions the edges of the view were left unbuilt and the tactical map's view box jumped around.
- Zoom is smooth and continuous instead of two fixed levels, and always uses the full-size art (the original swapped to
  half-size sprites when zoomed out). The battlefield shows from 480 lines of the world (closest) to 2160 (furthest),
  whatever the window's size; the GPU scales it to the window. Health bars, selection marks, strike timers and the
  pause and question overlays stay the same size at every zoom, and still blend with the ground under them as before.
  The zoom keys step the zoom, the zoom button switches between the furthest zoom and one world pixel per screen
  pixel, and scrolling keeps the same speed on screen at any zoom. The `Use90Pixel` and `Force45Pixel` settings in
  `PREFS.CFG` are no longer used.
- The menu and logistics screens are still 640x480, and are scaled up to fit the window.
- **Redux HD.** Maximizing the window goes full screen, and leaving full screen gives back the window as it was. The
  Preferences screen's FULL SCREEN switches it too, as Alt+Enter does. However it's switched (the Mac's green button
  too), the game starts that way next time.
- The in-mission UI follows the screen's scale: on a Retina screen or a scaled Windows desktop, it is the size it is
  on a standard screen instead of half that.
- **Redux HD.** INTERFACE SIZE alone sets how big the interface is. UI RESOLUTION, which did nearly the same, is gone
  from Preferences, and one set before is ignored.
- **Redux HD.** Preferences' DISPLAY groups its settings: the picture, the interface, the battlefield, and the frame log.
- Alt+= and Alt+- during a mission make the interface (tactical map, command palette, mech bar, unit overlays) bigger
  or smaller, from 100% to 200% in steps of 25%, without changing how much of the battlefield shows. It starts at AUTO,
  the size that keeps the original's proportions (the screen's lines over the original's 480: 200% at 1080P), which
  the keys step on from. Alt with the keypad's + and - does the same. The size is kept in `PREFS.CFG`
  (`InterfaceSize`), and the keys can be changed on the CONTROLS screen.
- **Redux HD.** The Preferences screen's INTERFACE SIZE sets the same size (AUTO, or 100% to 200%) for the next mission. AUTO
  shows the size it picks for the window, e.g. AUTO (200%). Without HD art (or on the CPU), AUTO picks the size nearest
  its own that shows every pixel of the interface as the same whole number of the window's: a 1440-line window shows 480
  lines, three window pixels each, where 540 lines took two or three (health pips and letters uneven). With HD art it does
  the same where that makes the interface bigger, as at 1440 lines (AUTO (225%)).
- **Redux HD.** DISPLAY's SMOOTH FONT (on by default) draws the words of CLASSIC's menus and battle smooth over the HD art, as
  they were. Off, they are the original fonts' own pixels, in the menus and the pictures' labels too: each a whole number of
  the window's where one is near its size (at 1080, 1440 and 1600 lines), its shape kept at 4K, and smooth elsewhere.
- **Redux HD.** With HD art, a building's health bar turns yellow below half its health and red at a fifth, as a mech's
  and a vehicle's do. The original's stays green until the building falls, and does without HD art.
- The game still draws in 256 colours as the original did; the GPU (Vulkan where available) scales the picture to the
  window.
- **Redux HD.** On a computer where Vulkan doesn't start, the CPU draws the game, the Preferences screen's RENDERER
  says VULKAN (FAILED), and HD OPTIONS shows the options only the GPU draws dimmed, each saying it needs VULKAN. The
  HD pack's battlefield art, which the CPU doesn't draw, is then neither loaded nor kept in memory.
- Palette changes appear on the next frame drawn instead of instantly.
- **Redux HD.** Hold V in a mission to see how far the selected units' weapons reach: a thin ring on the ground for
  each range the payload screen lists their weapons under (short, medium and long, in the colours of the command
  palette's S, M and L buttons), as far as the farthest of them shoots. With several units selected, each range is
  one outline round their reach together. A weapon destroyed or out of ammo no longer counts. The Preferences
  screen's RANGE RINGS turns it off, shows it while V is held (HOLD), or has one press of V show it and the next hide it
  (TOGGLE); the key can be changed on the CONTROLS screen.
- **Redux HD.** Without HD art, a range ring is about two pixels wide in a 1080-line window, whatever the interface size,
  as near as the picture's own pixels allow at each zoom; in a taller one it's as much wider. Before, zoomed out, it was
  thin and full of gaps.
- **Redux HD.** While you aim a jump, a dashed yellow line on the ground shows how far it can go: with several units
  selected, the ground they can all reach. It comes in where the ground is higher or lower, in gentle bends, and starts
  from the last way point when the jump will. A click past it is refused, as before; inside it, so is one on ground nobody
  can stand on. On a slope, a click right beside the line can go either way. The PREFERENCES screen's JUMP RANGE turns it
  on or off; the original's game has it off.

### Mouse

- The mouse cursor is the system cursor, so it moves smoothly even when the game's frame rate drops.
- Full screen, the cursor stops two points short of the screen's left and right edges (which still scroll the map),
  so edge scrolling no longer runs it into a screen corner and fires the corner's hot corner action (macOS's Lock
  Screen, Mission Control...).
- Scrolling the battlefield, at the screen's edges or with the scroll keys, keeps its speed at any frame rate. The
  original moved whole pixels each frame and dropped the rest, so the faster the game ran, the slower it scrolled. It
  crosses the screen at the original's pace at any interface size (SCROLL SPEED's AUTO), or up to three times faster.
- An item dragged in the logistics inventory moves with the cursor.
- The mouse wheel works; the original didn't use it. Over the battlefield, wheel up zooms in and wheel down zooms out,
  a little per notch. Over the tactical map it zooms the map, as its zoom buttons do. Over any list or text with a
  scroll bar (mechs, pilots, vehicles, inventory, a mech's weapon list in the repair bay and briefing, saved games, the
  tactical map's info and salvage pages, the mission results, the multiplayer game list) it scrolls a row or line per
  notch, as the scroll arrows do. A list inside another list scrolls first.
- **Redux HD.** Over the pause, a match's MENU and any other menu or question over a battle, the pointer is the menus'
  arrow, and nothing under it answers: it shows no name or health bar for what's there, and doesn't scroll the map at the
  screen's edges. Before, the pointer was still the battle's. It's the arrow over the battle's CHAT too.

- **Redux HD.** On an up-to-date Windows 11, the game asks Windows to hear a laptop's touchpad while you hold a key on the
  battlefield, so that SPACE and a tap makes a unit run. Windows ignores the touchpad for a moment after each key press,
  which could stop every tap. Your touchpad settings aren't changed, and the menus and typing in CHAT go by them.

### Keyboard

- The mission keys can be changed: the preferences screen has a CONTROLS button listing every command with its key and
  an alternate key. Click a key and press the new one, with Ctrl, Alt or Shift if you like; a key another command had
  moves, and the screen says which command lost it. Right-click clears a key, and DEFAULTS brings back the original
  keys. Keys that differ from the original are kept in `PREFS.CFG`'s `Controls` block.
- LAPTOP sets keys every laptop has, with no keypad, F-keys, Home or Page Up and Down, and none macOS keeps for
  itself:
  - aimed shots on Shift with U I O / J K L / M . (the keypad's layout);
  - lances on 1-4 (Shift adds, Ctrl makes) and 5 breaks them up;
  - support strikes on 7 8 9 0;
  - map scroll on Shift+arrows;
  - power up and down on P and Shift+P, and eject on Shift+E;
  - zoom on = and -;
  - hold Ctrl, R or H to force an order, a run or a jump.
- **Redux HD.** The CONTROLS, DEFAULTS, LAPTOP and DONE buttons are lettered as the game's own buttons are.
- **Redux HD.** On a Mac, Command works as Ctrl does: with a click it forces an order, with F1 it makes a lance.
- **Redux HD.** ABORT MISSION, and Enter while the Pause key has the mission paused, ask first. The original ended the
  mission at once.
- **Redux HD.** Any key or click ends a movie. In the original, only Escape did.
- **Redux HD.** With the mouse over the empty end of the units' bar, a key does its work once, as anywhere else. Before,
  the headlights went off and on again.
- **Redux HD.** Letting go of V leaves the order you're aiming as it was. Before, a jump picked on the command palette
  became a walk.
- **Redux HD.** On Windows and the Mac, Ctrl no longer stays held in a mission after you let go of it, when another program
  or the system takes its release. Every click added a waypoint until you pressed Ctrl again. And with LAPTOP's R or H,
  letting go with Shift or Alt also held ends the forced order.
- The system's input methods (an IME, or macOS's accent menu on a held letter) work in text fields only, so they no
  longer hold back or swallow mission keys.
- The CONTROLS screen names keys as your keyboard types them: on a German keyboard the keys right of 0 show as ß and
  ´ (not - and =), and Y and Z swap. `PREFS.CFG` keeps the US keyboard's names, so it reads the same on any keyboard.
  The key left of Z on European keyboards (< on a German one) can be bound too: it used to give the game no key.

### Sound

- Without a sound device, the game runs silently instead of quitting with "DirectSound was unable to initialize".
  Each sound still takes as long as it would on a device, so the operation briefing no longer waits forever for
  Betty's line.

### Multiplayer

- DirectPlay is replaced by TCP/UDP networking. One player hosts and the others connect to them.
- LAN games are found automatically. Internet games connect by `host:port`; the default port is 28800.
- **Redux HD.** A player whose computer drops out (switched off, asleep, off the network) leaves the game within half a minute, as
  DirectPlay dropped them. The players' computers check, not the games, so a slow or loading game never drops out.
- **Redux HD.** When nothing has come from the host's game for three seconds, a battle's chat says so, once: "Waiting for
  BOB's game." The units just stood still before, with no word why. An ordinary slow line's gaps don't show it.
- **Redux HD.** A player who drops out of a battle leaves no dead weight: their mechs and vehicles go to a teammate
  still playing, the one with the fewest units (on a tie, the first to join), who commands them as their own. They
  join the end of the teammate's mech bar, and keep their last orders until given new ones. Any that don't fit (a
  player commands 12) go to the next teammate. Their kills still count for the player who dropped. A teammate whose
  game is older is passed over, and a host whose game is older hands nothing on; with no one to take them, the units
  stand where they were, as in the original. The host's own mechs are handed on the same way when another player's game
  takes over as host (below).
- Modem, serial cable and lobbies (MPlayer, Zone) aren't supported.
- **Redux HD.** MULTIPLAYER offers INTERNET and LAN: the connection screen's modem and serial and its IPX or TCP
  question are gone. LAN opens the local network's games straight away. INTERNET lists the open games and joins a
  friend's by its code, with no addresses or ports. CANCEL goes back a step, and a game's EXIT back to the games.
- **Redux HD.** A player's name is never the computer's account name, the original's default: LAN and INTERNET start
  with the name entered before, or ask for one before hosting or joining.
- **Redux HD.** When the host's game leaves (it drops, quits, or EXITs the room), another player's game takes the room
  or the match over: the chat says who is now the host, and everyone's picks stay. In the match's battle, every unit
  stops and waits for new orders, as in the original. With no game able to take over (only older builds left), the room or match
  ends as before.
- **Redux HD.** When the host's game crashes in an internet game, another player's game takes over about 6 seconds after
  the crashed one has closed. Before, everyone waited about half a minute. After 5 seconds of silence from a host the
  games service has lost, the next player's game asks the service for the room, and nothing changes until it says yes: a
  host whose connection only dropped for a few seconds keeps the room. A crash as a battle loads still takes that half a
  minute. A host cut off for so long that another player's game took its room over, or for more than 5 minutes, leaves
  the room once it's back.
- **Redux HD.** A break in the games service no longer keeps another player's game from taking over when the host leaves
  or crashes soon after. Before, a player's game that wasn't back in touch with the service didn't ask it for the room,
  and stopped trying to get back in touch after 5 minutes.
- **Redux HD.** A player whose own connection to an internet game's host breaks no longer becomes the host of a second
  room that nobody can find. Their game asks the games service for the room for half a minute (10 seconds in a battle);
  if the host is still there, it says the connection was lost and goes back to the list of games.
- **Redux HD.** While that goes on, and while a game waits for its internet room's next host, its player reads
  "Reconnecting to BOB's game..." in the room, in the planning, as the battle loads, in the battle's chat (in the place of
  "Waiting for BOB's game.") and on the results.
- **Redux HD.** On Windows, a multiplayer game goes on hearing and answering the others while its window is moved or
  resized, or has a menu open. What the others did meanwhile shows once the window is let go. Before, a player who held
  the title bar long enough was dropped from the battle.
- **Redux HD.** A game that crashes in a room or its battle closes by itself, within 15 seconds and with no message box;
  its report is sent at the next start as ever. Before, the others waited on it until its player closed the box.
- **Redux HD.** A player whose game stops answering and is taken out of a multiplayer game leaves it in full: the others
  are asked again who is ready. Before, a room or a battle's start could go on waiting for them.
- **Redux HD.** The battle's results give the host REMATCH beside DONE: everyone comes back to the same room, with the
  same players, teams and picks. Not in a launcher's games, whose rooms are the launcher's.
- **Redux HD.** A room hosted from a launcher can play a co-op campaign whatever size the launcher gave it: it offers
  CHOOSE CAMPAIGN (CLASSIC's CAMPAIGN) while three players or fewer are in it, and is a room for three once a campaign is
  chosen. Before, only a room the launcher made for two or three offered it.
- **Redux HD.** The fan campaigns play in co-op too: each one's page in CAMPAIGNS has CO-OP, and a room's CHOOSE CAMPAIGN
  lists them. Every player needs the same version of the campaign. One without it is told to get it in CAMPAIGNS, and
  the host is told who lacks it.
- **Redux HD.** In a co-op battle the panel has SALVAGE beside CHAT, as in single player: the enemy 'Mechs left whole and
  what any player captured, one list for everyone. Alt+S opens it, Alt+C CHAT. The results share it out as before.
  Before, only CHAT was there. While the host has an earlier version, the others' lists stay empty.
- **Redux HD.** LosTech's and LosTech: Prometheus's battle panel says CHAT in co-op, in their own green and orange: its
  last tab said SALVAGE, or was 1998's grey. In single player their expansion missions' MAP page says SALVAGE: it said CHAT.
- **Redux HD.** Two co-op players share the third group of a mission with a third drop zone, two units each, the host's
  places first. It was closed to both. The mission's weight is as before, and the group stays closed while either
  player has an earlier version.
- **Redux HD.** Of three co-op players, one who leaves as the mission loads leaves the other two with the same units: the
  leaver's are in it on both, a teammate's. Before, one game could have them and the other not. As before while a
  player in the room has an earlier version.
- **Redux HD.** In a co-op room its host has left, the units a mission holds back for the players (1-2, 1-3, 2-1, 3-5, 4-1
  and 5-5) are its next host's, and the mission finds them. Before, they were nobody's, and 2-1's escort failed at once.
  As before while a player in the room has an earlier version.
- **Redux HD.** A room whose host went from a co-op campaign to a match and then left goes on as the match's: it was the
  campaign's again under its next host, or its players were sent back to their games.
- **Redux HD.** A room whose co-op campaign was called off, as when a player's game doesn't have its mission, plays a
  match again once its host chooses a map. Before, everyone was put back on Team 1 and START never lit.
- **Redux HD.** A multiplayer game's chat carries on: what's said in the room is there in the planning, in the battle and
  in the room again, until another room is joined or hosted. Before, the battle's chat started empty, and so did the
  room after it. A line typed and not sent is dropped as the match starts, so it goes to nobody it wasn't typed for.
- **Redux HD.** The battle's chat says an emoji as words, "(thumbs up)", as the room's does. Before, one typed there was
  left out.
- **Redux HD.** The battle's CHAT scrolls back through the match's chat, its last 250 lines: with the wheel over it, by
  pressing the wheel and moving the mouse, by dragging the lines, and with Page Up and Page Down while you type. It stays
  where you're reading as new lines come, and follows them again from the end or once you say something. Before, it
  showed only the last lines.
- **Redux HD.** A player away from a room for 10 minutes is asked "ARE YOU STILL THERE?", and leaves the room without an
  answer within a minute. Never in battle. An internet match's planning asks too, until the player presses BEGIN
  MISSION: the others wait for them. Co-op's doesn't.
- **Redux HD.** The host can REMOVE a player in the planning, as in the room, so one who has walked away no longer holds
  the others up: a right-click on their name in the bar (on their light in CLASSIC), or Enter with the keys on it. It
  asks first, and they can't come back for 10 minutes.
- **Redux HD.** No ready room: hosting or joining a game, from the menu or a launcher's `-host` and `-join`, goes
  straight to the session screen, which takes players until START. A player who joins sees the room as it stands
  (teams, mission, points, options) and the host's picks stay; one who leaves is taken off the screen and the game
  goes on.
- **Redux HD.** A room checks a game at the door. Before the host picks any match option, anyone joins, and an option
  a player's game doesn't have is greyed out for the room. Once the host has picked one, the room plays it as far as
  every game in it does (night with the headlights' sight, or without it while a game in the room hasn't it), and a
  game that can't play the pick that way can't join, and is told which option ("YOUR GAME DOESN'T HAVE THIS MATCH'S
  TIME OF DAY. UPDATE YOUR GAME TO JOIN."); the host's chat says so. A pick that plays the same in every version
  (dusk) lets older games in. Games from before this check say nothing at the door, so they join only a room whose
  host has picked no options.
- **Redux HD.** **Network route** in Preferences (GAME) says how the game reaches the host of a match started from a
  launcher: FASTEST, the default, times the ways there as it joins and takes the quicker; STANDARD takes the launcher's.
  Each player's is their own, whatever the others in the match have.
- **Redux HD.** The battle's latency line (Ctrl+Alt+P twice: a guest's to the host, the host's to each player) shows the mean
  of the last few messages' round trips, a number that can be read; the original's was the last message's alone,
  another with each one.
- Zoom works in multiplayer. The original locked multiplayer games to the zoomed-out view and greyed out the zoom
  button. Zoom only changes what is drawn, so players zooming independently doesn't affect the game itself.
- A launcher can premake a match: the host's command line (`-host`) can name the mission, each team's resource points
  and tech base, and who is on which team (`-matchmap`, `-team1rp`, `-team2rp`, `-team1tech`, `-team2tech`, `-slot`).
  Once everyone has joined, the game goes straight from "Waiting for Players" to the mech bay, without the ready room or
  the map selector. See the [manual](MANUAL.md#premade-matches).
- **Redux HD.** BRAKING is gone from Preferences, and a player's own turned on before is ignored: every mech stops as in
  the original, dead where its move ends. This build's game still joins an older Redux HD host that chose BRAKING, whose
  game brakes until it updates.
- **Redux HD.** The host can set a team's tech base to **ALL**, beside I.S. and CLAN: its players buy both sides'
  'Mechs and components. Every player's game needs to have it.
- **Redux HD.** A new campaign can be on **ALL** too, set in Preferences (GAME) or on CAMPAIGNS' TECH BASE: the side it
  doesn't sell joins its shop from the first mission (the Clan's, in MechCommander and Desperate Measures), and its
  saves keep it. A co-op campaign plays the host's choice. Off unless chosen; a campaign keeps the choice it started with.
- **Redux HD.** The session screen has a second tab under MULTIPLAYER CHAT, **MATCH OPTIONS**, where the host picks
  the match's weather (the mission's own, clear, rain, a downpour, light snow, snow or a blizzard), its time of day
  (the mission's own, day, dusk or night), and whether there are artillery strikes, sensor probes, sensors and
  mines. Every player sees the host's weather and time of day over the mission's and over their own WEATHER and HD
  LIGHTING choices; a player with either off sees the original's clear day. Whatever the player sees, units see as far
  as in a mission set at the host's time of day (as the editor's dusk and night missions: 0.8 and 0.6 of the day's
  sight), and the weather changes sight, long-range aim, footing, fires and vehicles' speed (see the
  [map editor's guide](EDITOR.md#weather)). Each is played only if every player's game has it, as each says when the
  session screen opens: while one lacks it (a game that says nothing, as the original's, lacks them all), the match
  plays the mission's own (artillery, probes, sensors and mines on) and MATCH OPTIONS names whose games lack it. The
  guests see what the match plays, and new chat makes MULTIPLAYER CHAT blink behind the options. A launcher sets them
  with `-matchweather`, `-matchtime`, `-matchartillery`, `-matchprobes`, `-matchsensors` and `-matchmines`
  (`-matchbraking` is taken and changes nothing).
- **Redux HD.** At night the mechs' and vehicles' headlights change sight: units see half as far as by day all round, a
  lit unit's headlight shows the ground ahead to 85% of the day's sight, and the enemy sees a lit unit from as far.
  **LIGHTS** (N) turns the selected units' headlights off or on. In a night mission, and in a match at night when every
  player's game has it (see the [map editor's guide](EDITOR.md#time-of-day)). Without HD LIGHTING (or with the SOFTWARE
  renderer) the night still shows: the world dimmed through the original's own darkening tables, a lit unit's
  headlight showing the ground it lights as drawn.

### Files and Saves

- The game reads its data from your MechCommander Gold folder and never writes to it. See the
  [manual](MANUAL.md#running-the-game) for how the folder is found.
- Started from somewhere else, the game finds the folder itself: on a Mac beside the app, in the Applications folders
  (including inside a Wineskin, Porting Kit or Kegworks app) and in CrossOver's bottles. If it finds more than one
  copy, or none, it asks, and it remembers the answer. Hold Option as the Mac app opens to choose again.
- Saves, preferences and temporary files go to `%APPDATA%\MechCommander Redux\`, or to the folder given with `--user`.
  Saves left in the MechCommander Gold folder still show up. Deleting one in the game removes it from there too;
  saving over one keeps the new copy in your profile.
- **Redux HD.** `prefs.cfg` keeps only the settings you changed from their defaults, so a later version's new
  defaults reach the ones you left alone.
- Data files saved with Unix line endings load correctly, so edited files work.
- A file name the game gets from a save, a mission or another player can't climb out of these folders with `..` or
  switch drives.
- **Redux HD.** When two of the game's `.fst` archives hold the same file, the one first by name is read, on every
  system, as Windows lists them. A loose file still comes before any archive.
- **Redux HD.** The HD pack keeps at most 128 of its archives open at once, so a long session can't run out of the
  files the system lets a game open and lose HD art for what it shows later.
- **Redux HD.** A fan campaign's save remembers which mission it opens on by name, so it still opens that mission after
  an update moves it. If the campaign no longer has the mission, LOAD GAME says so and leaves the save alone.
- **Redux HD.** Mods, in single player: put a mod in the game's `Mods` folder, a folder or a zip as its author made it, and
  turn it on in MODS, in the main menu. MODS says what each one changes. The game's own files stay as they are, and updates
  leave your mods alone. See the [guide to mods](MODS.md).
- **Redux HD.** Two mods work together, even with the same file in both: only what each changes is used. Where they change
  the same thing, the higher in MODS' list wins, and MODS says what it is. Drag a mod to move it.
- **Redux HD.** A campaign's save keeps its mods' changes, so it plays on with a mod turned off or gone. If other mods are on
  now, LOAD GAME asks which to use.
- **Redux HD.** Fan campaigns, co-op and matches play without mods. A fan campaign's page says "Off in this campaign" while a
  mod is on.
- **Redux HD.** For a mod's author, `--mod` says what a mod changes and what the game can't use in it, and packs it as one zip
  with its name, version and authors. It also adds, lists and removes mods. See the [guide to mods](MODS.md#the-mod-command).

### Mission Editor

- The Mission Editor from the MechCommander Gold CD is rebuilt as a native 64-bit program (`MCEditor.exe`) on current
  MFC, in one file. It needs no MFC 4.2 DLLs, no Microsoft Jet or DAO database engine and no Visual Basic runtime, and
  registers nothing with Windows. The original registered itself as an OLE automation server on every start, though
  that server had nothing to call; the rebuild doesn't.
- The mission script writer (the original's Visual Basic `FitAbl.dll`) is rebuilt into the editor and writes the same
  `.FIT` and `.ABL` files.
- **Help > About** shows Redux HD's version. The original's had its own and `FitAbl.dll`'s, which is part of the editor now.
- The mission database is SQLite. The first time the editor opens it, it converts `Teditor\FitAbl.mdb` into
  `FitAbl.db` next to it and uses that from then on; the `.mdb` is left untouched.
- On its first run, the editor copies its own files (the `Teditor` folder and its six sounds) from the CD, a mounted
  CD image or an old editor folder. Nothing on the CD is run, and nothing is written to the registry.
- The editor finds the game in its own folder, or in the folder given with `--data`.
- **Redux HD.** **Mission > Time of Day** sets a mission at day, dusk or night. Units see less at dusk and night, and with HD
  lighting on the game shows the mission darker. See the [map editor's guide](EDITOR.md#time-of-day).
- **Redux HD.** **Mission > Weather** sets a mission in clear weather, rain, a downpour, light snow, snow or a
  blizzard. With WEATHER on, the game rains or snows on the mission; in a match whose every player's game has it, the
  weather changes play too. See the [map editor's guide](EDITOR.md#weather).
- **Redux HD.** Match maps for Redux HD: the computer's units on Team 1, Team 2 or a third side (coming in at a time,
  or kept for a script), structures and turrets on any of them, up to 65,536 turrets and 232 units; **Mission > Third
  Side**, **Time Limit**, **Match Options** and **Preview in Redux HD**; the counts and what the map needs in the status
  bar. Saving draws the map's briefing map and minimap in Redux HD's look, and the distribution file packs them. See
  the [map editor's guide](EDITOR.md).
  A computer unit's escort or kill order on a match map guards or hunts the unit it names, as on a single-player map.
- **Redux HD.** A new look: a toolbar, menus and docked panes that can be moved, resized and closed (**View** brings
  them back), dialog boxes laid out alike, sharp text at any Windows scale, and a dark or light theme
  that starts as Windows is set (**View > Dark Theme** switches it). The tactical map stays open beside the map, and
  terrains, overlays, buildings and units are picked from lists of pictures.
- **Redux HD.** Map Features has a search box, which shows what matches from every page at once.
- **Redux HD.** **Edit > Find** (Ctrl+F) finds buildings, units, drop zones, walls and bridges on the map and marks them.
- **Redux HD.** **View > Problems** lists what is wrong with a map while it's being made, with the status bar showing how
  many: what stops a save, orders whose target is gone, units and drop zones where nothing can move, and gate and turret
  controls that aren't linked. A click selects the piece.
- **Redux HD.** The lists, the tactical map and the mission preview show the HD art where it's installed, in full or 2x,
  and 1998's where it isn't. The map being edited still shows 1998's.
- **Redux HD.** A unit's Destroy Structure order can name a wall, light wall, heavy wall, bridge or rail bridge.
- **Redux HD.** Solo maps hold up to 232 computer units (45 before), and 1998's limits on a solo map's objects (1,000,000
  bytes, 400 in play) are gone: Redux HD plays maps past them. A match map any game can play keeps to what 1998's game
  holds.
- **Redux HD.** 20 more objects can be placed, which the game's files held and the editor never offered: large rocks, more
  dead forest, a seismic sensor, and versions of listed buildings that were missing.
- **Redux HD.** Cut, copy, paste and duplicate part of a map (**Edit**, or right-click it): Ctrl+X, C, V and D. Drag a
  box over it, and its buildings, units, walls, roads and ground go together. What you paste follows the pointer, green
  where it fits, until you click; the ground around slopes to it and blends in. **Paste Without Ground** (Ctrl+Shift+V)
  puts the rest on the ground that's there. Units keep their settings and orders, control buildings their links to what
  was copied with them, and a copy can be pasted into another map.
- **Redux HD.** Saving a big map takes a second or two on an old laptop, where it took most of a minute, and says it's
  done in the status bar instead of a box to click away.
- **Redux HD.** Right-clicking a building or unit selects it.
- **Redux HD.** **File > New** asks for the map's size, 120, 180 or 240 tiles a side, and its ground, for a match or a
  single-player mission.
- **Redux HD.** **File > Open** lists your maps and the game's own by the names CHOOSE MAP shows, and opens a finished map
  with its mission: the units and their orders, the objectives and the settings. The original opened only maps made in
  it. A mission written by hand keeps what the editor can't read out of its script as a note. Its buildings are known by
  their places in the map's file, as in the game. A map of the game's own that was made in the editor opens whole, from
  its mission's text in the game's files.
- **Redux HD.** A computer unit takes up to 16 orders, one after another (**Orders**, in its settings). Each ends by itself
  or at what you choose: a time, a hit, damage, an enemy near, something destroyed or captured. A list can start over, and
  there are new orders to patrol for a number of rounds and to withdraw from the map. The original gave a unit one order
  for the whole mission.
- **Redux HD.** A computer unit can go to a repair bay of its side once it is damaged so far, and come back mended.
  Vehicles go to vehicle bays.
- **Redux HD.** Computer units can focus their fire (**Focus fire**, in a unit's settings): each prefers the enemy that
  most of its side fires at, of those in its reach.
- **Redux HD.** A computer unit with the order **Destroy Unit** fires at that unit though another enemy is nearer. The
  original's fired at the nearest.
- **Redux HD.** A copy of one of the game's maps keeps the pavement and tracks under its buildings, and the places where a
  dirt road ends at a paved one. The original left them out.
- **Redux HD.** Set what a unit carries (**Equipment**, in its settings), and a single-player mission's starting 'Mechs,
  vehicles and MechWarriors (**Mission > Starting Force**) and shop (**Mission > Shop**). The original needed the
  mission's files changed by hand, and wrote over them at the next save.
- **Redux HD.** A mission has up to eight objectives, each with its number, time limit, marker and reward, and more
  kinds of them: hold buildings, guard or destroy so many units, or decided by events. Each target of an objective has a
  line of its own, and the box is as high as its rows need.
- **Redux HD.** A match map's drop weight goes up to 1,200 tons, as a solo mission's does. The original stopped at 990.
- **Redux HD.** **Mission > Events** makes things happen in a mission: when something is captured, destroyed or damaged, a
  unit comes near or fights, a time is reached or an objective is done, the game shows a message, wakes or brings in
  units, gives them new orders, opens a gate, changes a building's side, calls an artillery strike, makes an earthquake or
  decides an objective. Each reads as a sentence, and places are picked on the map. A unit given the order it is on, to
  run or to fight from further away, goes on from where it is.
- **Redux HD.** A mission is kept as a text file beside its map (`NAME.mission.json`), which you can read, change, compare
  and share. The map editor's `--map` command makes, checks, changes, pictures and tries out a map without its window,
  for scripts and AI assistants. See the [map editor's guide](EDITOR.md).
- **Redux HD.** The scripts you write for a mission and its units are compiled as the game compiles them: **Problems** and
  `--map check` say the file, the line and the mistake, and a mission isn't saved with one.
- **Redux HD.** Give a map to other players as one file: **File > Write Distribution File** writes `NAME.mcgmap`, with its
  author and version. Put it in the game's `Maps` folder to play it, and take it out to remove it. The game checks it
  first, and it can't replace the game's own files. Old `.dpk` files work there too. The map editor opens what's there.
- **Redux HD.** A match map with more than 64 turrets plays whichever editor made it: the game counts them itself. One
  made with the original's editor stopped the match as it loaded ("Too many turrets for multiplay").
- **Redux HD.** Make a campaign of your own missions: a short text lists them in order, and it's given to players as one
  `.mcgmap` file. It's in CAMPAIGNS, with one company from its first mission to its last, and saves as any campaign.
- **Redux HD.** The map editor opens the missions of the campaigns, the solo missions, and solo missions made in the 1998
  editor (an `.fst` and an `.sol` file) with their units and objectives, to change and save as your own. A solo mission's
  starting force and shop come too, and so do the scripts that their map makers wrote, as events that you can change. Each unit
  starts exactly where it did, and takes the same ways until you change the ground. Buildings, trees and drop zones keep
  their exact places too, and a drop zone takes as many units as it did. Notes say what a copy doesn't have. See the [map editor's guide](EDITOR.md#a-solo-mission-or-a-mission-of-a-campaign).
- **Redux HD.** In such a copy, more of the mission is yours to change in the editor: the parts that the capture of a building
  gives, the units that a script brings in or wakes, and the places that it shows. An objective to destroy a whole
  group is one of the editor's own too. The marker of an objective stays where the mission has it.
- **Redux HD.** The events of a solo mission can do what the scripts of 1998's missions do: switches, counters and timers,
  an event that happens all the while, units that are lost, captured or withdrawn, a gate that is open or closed, and
  buildings turned on or off, seen by sensors, given another picture or salvage. They can also give the player a strike or a
  sensor probe, close a repair bay, play a sound or end the mission.
- **Redux HD.** An event of a solo mission can show a place to the enemy, as 1998's missions do.
- **Redux HD.** In a solo mission that you make in the map editor, the enemy's 'Mechs do not go to a building for repairs
  because it can be captured.
- **Redux HD.** In the map editor, the **Building Settings** of a solo mission have the parts that the player gets for the
  capture of the building. Before, only the mission's text file had them.
- **Redux HD.** An event of a mission can set the speed of a train, or stop it, in a copy of a mission that has a train.
- **Redux HD.** The search of the map editor's **Open Map** box finds a mission of the game by the name of its file too, as
  "mis0101".
- **Redux HD.** On a Mac, the map editor's list has the names of the campaigns' missions, "Campaign 1-1: Liberate work
  camps", as on Windows. Before, it had their files' names.
- **Redux HD.** The map editor does not close by accident when you raise the ground beside a very steep slope of an old map,
  and does not show a different slope there.
- **Redux HD.** In a solo mission that you make in the map editor, an objective to destroy the enemy's Sports Cars or
  Salvage Rigs, or to guard yours, counts them. Before, it counted another vehicle.
- **Redux HD.** All groups of a side stay in the mission when a group loses its only unit to another group. Before, the units
  of the groups after it did not fight as a group.
- **Redux HD.** When you save or delete a mission in the map editor, a match map or a mission of another person with the same
  name stays.
- **Redux HD.** The map editor has a **Campaign** box (File menu, and the start box): put your solo missions in order and
  in operations, see what's to put right, and write the file for players, with no text to write and no command.
- **Redux HD.** Your own scripts: a mission's own part (`NAME_OWN.abi`) and a unit's own script stay as you wrote them when
  the map is saved. The own part can have a third function, `OwnLast`, which runs at the end of each pass.
- **Redux HD.** When a file that a mission's scripts use is missing, the map editor names it. Before, it did not check the
  scripts, and did not say so.
- **Redux HD.** Elementals can be the computer's units in a single-player mission, and 24 civilian vehicles can be placed on
  any map.
- **Redux HD.** F1 and **Help > Help Topics** open the [map editor's guide](EDITOR.md) in the browser, and Shift+F1 its part
  about the tool in use. Windows 10 and 11 can't show the original's help file.
- **Redux HD.** Every two minutes a mission with new changes is kept in `Teditor\Recovery`. If the editor closes before
  it's saved, the next start offers it back.
- **Redux HD.** The pointer moves smoothly over large maps, and drawing and erasing on them is faster. The original draws the
  whole map again for each movement.
- **Redux HD.** The editor has a new icon at every size Windows shows: the original's map, grid and mark, from the HD art.
- A crash writes a stack trace and `MCEditor.dmp` beside the exe instead of showing a dialog.

---

## Bug Fixes

### Crashes and Hangs

- Clicking, moving or jumping toward a point past the edge of the map, or a missed shot landing off the map, no longer
  reads and writes memory outside the map.
- A vehicle or 'Mech at the very edge of the map no longer reads the slope or the height of ground outside it (OB-325), as a co-op
  guest's vehicles did when the host's game went silent and they drove on to the edge.
- A unit still slowing down as its way is planned again, or Elementals with more than one move queued, no longer stops the
  game with "Bad Move Goal" (OB-327): it plans its way again from where it is.
- A mission's script that gives a building a moving picture it doesn't have no longer has the game read memory past its
  pictures (OB-328): the building shows its plain one.
- A missing target, owner, pilot or appearance no longer crashes combat, the interface, the briefing or the mission
  results.
- An artillery strike, explosion, fire or train meeting an object without a type no longer hangs the game.
- A train derailing and splitting in two no longer crashes, and neither does a map with 64 trains.
- A team tracking more than 200 contacts no longer overruns memory.
- A unit looking for targets among more enemies than its mission script's list holds no longer overruns memory;
  the list takes the nearest that fit. A long match on the Starbase, whose Renegades hold about 400 objects, could
  reach it (OB-276).
- A route longer than the pathfinder allows for no longer overruns memory.
- More than 100 timers running in the menus no longer overruns memory.
- Damaged or hand-made game files (missions, maps, tile sets, pictures, fonts, sounds, saves, sprite and archive
  files) are checked as they load. One the game can do without is skipped, and a save it can't read stays in the list
  without its details. A mission it can't play ends with a message saying which file is wrong and why. The original
  read and wrote past such files' data.
- A picture whose file ends before the picture does, as a fan campaign's map can, no longer reads past the file: the
  rows it holds are drawn and the rest left blank (OB-278).
- A mission script asking for more entries than its array holds, or recursing without end, no longer overruns memory
  or the stack; the script stops with an error.
- A Hollander falling backwards from a run, or an Atlas falling backwards with its arm turned a little toward its
  target, no longer reads its pictures from past the end of its art, which lists frames it doesn't hold. The part is
  drawn from the nearest art the mech has: the fall from standing, or the arm's next facing (OB-190).
- A line said in the chat by a player the room hasn't numbered yet no longer reads past the players' colours. The name
  shows in grey (OB-271).
- **Redux HD.** A match map whose ready-made force names a mech version the game doesn't have no longer ends the game
  as planning begins. The mech's standard version takes its place.
- The DATA page no longer crashes when a pilot comes aboard the vehicle it shows (a prison captured), or when a friendly
  train is clicked while it shows a 'Mech.
- A pilot's video no longer crashes when the mission takes the pilot's unit away as it plays.
- The game no longer crashes when a mission takes away what one of your units is on its way to capture (OB-313): the unit
  stops where it is. In co-op it ended the host's game, and with it everyone's mission. 0.9.4 has this crash too.
- A right-click on the card of a unit the mission hasn't brought in yet no longer crashes the game. Only a mission
  started with `-mission` shows such a card, as the expansion's mission 3-1 does.
- **Redux HD.** The game no longer crashes as it closes, or as you come back to it, with some overlay programs running.
- **Redux HD.** Picking up a MechWarrior in CLASSIC's PURCHASING or 'MECH BAY no longer ends the game with "Unknown Sound
  File Format!" when the MechWarrior's voice has no line for it, as in DSC Raid. The MechWarrior says nothing.
- **Redux HD.** A mission whose script has a mistake no longer ends the game as it loads. SOLO MISSIONS and a match's room
  say which script, which line and what's wrong, and don't start it. They compile the scripts as the mission's load does,
  so any mission that loads still starts.
- **Redux HD.** The game no longer closes at once when the graphics driver has no memory for a mission's ground as it
  loads. It lets go of the HD art and the last mission's ground and tries again, twice. If there's still no room, you're
  back at the briefing with your company as it was, or in the battle you loaded a save from, and the game says so. A
  match, or a mission started with `-mission`, says so and closes.

### Combat

- Rear torso hits on mechs, vehicles, elementals and turrets no longer read damage data from outside the unit.
- Units with a top speed over 999 no longer read their speed from outside the speed table.
- Neutral turrets no longer use a map column as their visibility flags.
- A turret no longer overruns its list of 8 contacts.
- Mechs whose sprites hold fewer hot spots than they have weapons no longer read past the hot spot list.
- Shots now fly to the spot they hit. In the original, bullets, laser beams and Gauss rifle (railgun) bolts flew to a
  point on the target picked by the firing weapon's mount, while the impact played where the shot hit, so hits often
  looked like misses. Damage is unchanged.
- Missiles and cannon shots that hit now fly all the way to the target at any frame rate. The original's test for a
  shot reaching its target holds at 15 frames a second; at 60 or 120, the target's sprite shifting between its
  animation frames could end the flight, and the hit landed at once, mid-flight (more than a quarter of LRM hits at
  120). At 15 frames a second or fewer nothing changes.
- The battle plays the same wherever you look (OB-294). The original did part of it while drawing: a building burned
  down, an explosive tank went up, a felled tree settled, and a 'Mech's jump or stride came to its end, only on your
  screen. They now happen everywhere, once a turn, as they did in view, and never while the game is paused.
  A unit's sensor range also follows its speed every turn, not only while the tactical map is up to draw it.
- A withdrawing unit leaves once none of its enemies is near, or once it's cornered and out of your units' sight, and a
  bailed-out vehicle crew is gone once none of your units is near enough to see it (OB-294). In the original both left
  the moment they were off your screen. A match keeps the original's rule for both.
- Units stop shooting at a 'Mech or vehicle once it has left the map, and an order to attack it is over (OB-323). Nor
  does it still show on sensors, guard a building from capture or keep its ground blocked. In the original they fired on
  at the empty ground where it left, wasting ammo and holding their order.
- A 'Mech or vehicle shot down on its way out blows up and leaves its wreck, and counts as a kill (OB-324). In the
  original it could vanish where it stood, as if it had got away.
- **Redux HD.** A 'Mech or vehicle that leaves the map while you're looking at it fades out over a second, walking or
  driving on. In the original it was gone from one moment to the next.
- **Redux HD.** A group sent running finds its way as a group (BETTER PATHFINDING). Each of your units takes the shortest
  walk there. The faster ones take another street where one is nearly as short, go round a slower one in their way, and
  leave the last to arrive the nearest place to stop. In the original they all take the same route through the middle of
  each area's edge, stop behind the slowest, go on as it steps clear, and stop again a step later, all the way there. A
  match's host sets it in MATCH OPTIONS, and a co-op mission plays the host's setting; either plays the original's while a
  player's game lacks it.
- **Redux HD.** With BETTER PATHFINDING, your units find their way through forest burned down and over walls knocked down
  in the battle, running or walking, however far you send them. In the original only a short move goes through such a
  gap. A longer one keeps to the ways the map came with, even all the way round.
- A target standing still gets easier to hit as quickly at any frame rate as in the original at 15 frames a second.
  The original timed how long the target had stood by adding the frame's length at each to-hit check (a few times a
  second, and at each shot), not by the clock, so the higher the frame rate, the slower the bonus built: at 120 frames
  a second, 8 times slower than at 15 (OB-193). At 15 frames a second nothing changes.
- Above 15 frames a second, the units' pilots rethink their plans one a frame. Every 2 seconds each pilot rethinks,
  with a group of others that falls due at the same moment; the original ran the whole group on one frame, which at 60
  or 240 frames a second made that frame several times slower than the rest, a hitch five times a second in a big
  battle. A pilot now waits for a frame no other pilot rethinks on, never past the 1/15 of a second it would have
  waited in the original. Orders are taken at once, as before. At 15 frames a second nothing changes.
- A mech component that was already destroyed and then hit again, for example when its limb was blown off, no longer
  shows in its normal colour on the payload page. Its health wrapped around instead of staying at 0, so a destroyed
  Gauss rifle (railgun) could look undamaged while a destroyed ER laser showed red.
- A mech sent somewhere as it powers up, as after a repair, no longer says "I can't get through this way" when it gets
  there. When the order ended, the original gave it again from where the mech stood, and a mech that had stopped beside
  a spot it couldn't stand on found no way to it (OB-196).
- **Redux HD.** With `RepairWalkOut` in `PREFS.CFG`, a mech repaired at a repair bay walks out of it by itself, as the
  original's repair order means it to. The original powered the mech up in a way that dropped its walk out, so it stayed
  in the bay until ordered out (OB-197). In matches and co-op too: the host's setting decides for every unit, and a
  host without it keeps the original's.
- A unit sent far no longer stops at the first doorway on its way. A long move is planned leg by leg, from doorway to
  doorway between the map's areas, and when the unit's path paused on the way (for a pivot, a mine or a group's wait),
  the original planned it again to the leg's doorway alone, and the order ended there. The computer's units finish such
  moves too (OB-272).
- A Rail Gun's shot lands at any frame rate (OB-298). The original waited for the shot's tail to come near enough to the
  target, which the Rail Gun's long shot manages at 15 or 30 frames a second, but from about 70 its blue ball hung at
  the target for the rest of the battle, its flash kept following the mech that fired, and the hit never did its damage.
- A unit sent to capture something another of your units has taken by the time it gets there, or that is destroyed on the
  way, goes on to its next order (OB-314). In the original, and in 0.9.4, it stood there for the rest of the mission, and
  the orders you had queued after never came.
- A unit you order to attack in a campaign whose rules stop it far from its target (Darkest Hours' and Prometheus's 150 m,
  where 1998's say 70) comes as near as its own weapons need (OB-321). The original stopped every unit at the rules'
  distance, so one with only short-range weapons circled out of their reach and never fired. 1998's campaigns and
  multiplayer play as before.

### Logistics and Menus

- Escape answers a yes-or-no question with CANCEL; it used to answer OK, so Escape on "Are you sure you want to exit?"
  left the game, and at the 'Mech bay's refit question took the damaged parts off (OB-074). A message with one button
  still closes with Escape.
- **Redux HD.** A MechWarrior of a fan campaign who has another's voice no longer says the other's name when picked up in
  CLASSIC, or before a message on the radio. In Prometheus, Cleopatra and Leya both said "This is Isis."
- **Redux HD.** CHANGE FORCE after a lost mission opens the briefing with the units you dropped still in their slots. The
  original emptied them.
- A campaign with weapons and sensors of its own (LosTech's) keeps the spare ones. A save, a mission's start and its
  results listed only the original's 50 parts, so the others were gone after each.
- Dragging the scroll thumb of a logistics text box no longer crashes.
- Stray text no longer follows the refit dialog's messages.
- Dropping a unit with the right mouse button when no drop slot is free no longer corrupts memory, and a unit that is
  too heavy for a slot no longer lands in a random one.
- Saving to the empty save slot no longer reads its freed name.
- Cancelling out of the network screens no longer fills the selected game with unrelated values.
- Loading a campaign that replaces a mech no longer leaves the repair screen pointing at the deleted mech.
- A vehicle crew name of 9 or more characters no longer overwrites the vehicle's speed, structure and armor.
- Empty inventories, and items with fewer copies than their count, no longer crash the inventory.
- The briefing no longer crashes on a mech without a pilot or engine, or on a missing movie.
- The briefing's operation movie plays once, from its start, however quickly it is clicked again. In the original, a
  second click on OPERATION BRIEFING before the movie began, or one while it played, stopped it and left the operation
  picture, and MISSION BRIEFING clicked just after it flipped back to the movie (OB-191).
- The mission results no longer crash without a best pilot, and no longer overflow when they find more pilots than they
  made room for.
- With two or more campaigns, the campaign name is no longer garbage.
- The purchase and repair tickers no longer show garbage text.
- The marks of a fourth or later drop zone no longer overwrite the drop zone data.
- Fixed several memory leaks in the logistics screens.
- A save, the game's own between missions or one you make, is written beside the old save of its name and replaces it
  only once it is all on the disk. A save that fails, or a crash or power cut while it's written, leaves the old one
  as it was, and the game no longer says the game was saved when a write came up short (OB-200). The original wrote
  the file afresh in its place, so the old save was gone as soon as the new one began.
- A save named tpak0, tpak1 and so on loads. The original made the save's campaign file under its name beside the
  MechWarriors' files, which have those names, so one of them replaced it and the save, said to be saved, didn't load
  (OB-270).
- A campaign mission whose script is named differently from its mission file passes its results on to the next
  mission. The original saved a mission's results under its script's name and the campaign looked for them under the
  mission's, so a fan campaign's copy of a mission that kept the script of the one it copied (X-Ray Remastered's
  PARedux) lost its salvage and losses, and in Redux the next mission's load found no results and the campaign stopped
  (OB-273).
- A campaign mission that gives you a 'Mech with a MechWarrior you already have no longer crashes the next briefing
  or gives you a second copy: the 'Mech joins your 'Mech bay without a pilot. The original matched the returning
  MechWarriors by callsign, so the gift overwrote yours when yours was in the force, and the force's pilots each moved
  one place, the last past the list (OB-275). 1998's campaigns give no MechWarriors; fan campaigns do (Prometheus
  gives BURNOUT twice).
- Dismissing a MechWarrior, losing one in a mission or taking a 'Mech out of a match's drop always removes that
  MechWarrior. The original looked for them by the last byte of their number, and gives out a new number each time it
  reads a MechWarrior: past 255, another one could go in their place, or the dead one stay. A dismissal pays only for a
  MechWarrior who leaves (OB-098).
- After a mission, a 'Mech in the force without a MechWarrior (one taken out of it on the 'MECH BAY) stays in the
  force. The original read the first MechWarrior as its pilot: when that MechWarrior ejected or was killed, the
  pilotless 'Mech went to the 'Mech bay in place of theirs, every other 'Mech's MechWarrior moved up one, and the game
  could crash (OB-283).
- A save file far longer than any the game writes (damaged, or made up) is refused before it's read. The original copied
  the whole file into memory to check it, whatever its length (OB-201).
- The settings are written beside prefs.cfg and replace it only once they are all on the disk, so a power cut or a full
  disk as you press ACCEPT leaves the old settings as they were (OB-245). A prefs.cfg that can't be read starts the game
  with every setting at its default. The original emptied the file before writing it again, and checked none of the
  writes; a file left empty or cut short then stopped the game from starting until it was deleted.
- **Redux HD.** REPORTS turned on in Preferences sends nothing until you press ACCEPT. Before, and in 0.9.4, a short
  report could go before then, when an internet game's connection ended behind the screen or a player couldn't join your
  match over their game data, and CANCEL couldn't take it back.
- **Redux HD.** The menus are remade, and the 1998 screens are gone with these bugs of theirs:
  - A component picked up with the right mouse button could be lost when it couldn't be mounted (OB-079).
  - Ticker text wider than the ticker never scrolled (OB-072). The ticker is gone: the hint line and the players' row
    do its jobs.
  - Clicking the mission results' scroll bar scrolled to about 15 pixels below the click (OB-057).
  - The purchase screen's chat button stopped blinking for new messages (OB-096).
  - The Ctrl+Alt resource cheat on the purchase and repair screens never fired (OB-077).
  - A key typed after a shorter text brought back what a longer one had left past its end (OB-161).
  - Backspace left the deleted character on screen until the next one was typed.
  - An over-long centred line of briefing text showed its last character twice.
  - Dragging the internal structure or engine slider left only redrew its knob after the repair.
  - Logistics widgets leaked a little memory when destroyed, and the vehicle pane each time it was redrawn.
- Refitting a mech assigns its critical slots as intended. This changes how the game plays, because a component is
  lost with the location that holds it.
  - Large weapons are spread over the side torsos and arms. The original put nearly all of them in the left arm, so
    losing that arm took most of a mech's firepower with it (the bug fixed by the community "left arm" patch).
  - Each jump jet takes one slot, in the leg with fewer jets. The original miscounted the jets and put each one in
    every empty slot of a leg.
  - A weapon is never put in a full location. The original wrote it over the first slot of the next location.
  - The Rail Gun and Light Gauss Rifle get a critical slot. The original took them for equipment and gave them none.
    They still fired, but critical hits and losing their location never destroyed them, their fire arc ignored the
    torso's turn, and each shot read its starting point from outside the mech's body locations.
- **Redux HD.** RETRY SAME FORCE goes straight back into a mission that has units of its own on your side, as into the
  others. It stopped at the briefing.
- **Redux HD.** A campaign save the disk doesn't take, before a mission or after one, says so and can be tried again. The
  original went on in silence, and the next LOAD GAME was a mission back. In a co-op campaign, a seat change or any
  player's buy that can't be saved is undone, even when the disk is full, so every player has the same campaign.
- **Redux HD.** LAUNCH ANYWAY, past a save the disk didn't take, stops at the briefing if the disk can't take the
  mission's start either, and says why. The company stays as it was, its drop in place. The mission went on with its
  start unwritten, and the company, saved nowhere, was lost.
- **Redux HD.** A won mission is saved as its results come up, so quitting the game on them keeps the win. It was saved
  on the way to the next briefing, and LOAD GAME was a mission back.
- **Redux HD.** A battle saved with the minimap's DATA page on a 'Mech, or on a vehicle with passengers, loads. It
  crashed the game at every load.
- **Redux HD.** A battle loads with the minimap as it was saved: put away, it comes back out at its tab, and the command
  palette's zoom button and arrow show the view zoomed out and the palette open. Put away, it stayed off the screen for
  the rest of the mission. The same after a change of INTERFACE STYLE.
- **Redux HD.** A scroll key held as F8 loads the battle doesn't scroll the view on after it. A click held as F8 asks
  before leaving the mission doesn't act under the question: a strike being aimed went off.
- **Redux HD.** An order's key held (EJECT, RUN...) as the pause menu, F8 or another window takes the keys ends with
  them. The next click gave the order: a 'Mech's card clicked ejected its pilot.
- DATA keeps its unit when a train's car is clicked with no unit picked, whatever page the minimap shows, as it did on
  DATA. Off DATA, the car was taken, and DATA opened on an empty page under the last unit's buttons and picture.
- No pilot's card starts the next mission, RETRY or REPLAY lit, by the radio or the mouse at the last one's end.
- A lost mission played again still requires the vehicle or 'Mech it required the first time (OB-287).
- The 'MECH BAY's weapon list (CLASSIC's, in Redux HD) takes off the copy of a weapon whose line was picked (OB-291).
  With two of one weapon, one damaged, listed after a weapon of the same range, the original took off the sound one and
  left the damaged one fitted.
- **Redux HD.** CLASSIC's metal and stone run the full width of a wide window without the HD art and with an older HD
  pack too, in the page's own pixels and never repeating, on every page, in the room and on the fan campaigns' pages. A
  narrow strip of them was repeated across, or bands of them stopped short.
- **Redux HD.** CLASSIC's slide between BRIEFING, PURCHASING and the 'MECH BAY draws each page once and moves it. On a PC
  drawing without its graphics card, it drew both again every frame.
- **Redux HD.** CLASSIC has the original's mission results again: its panel, its pilots' boxes and its salvage list,
  which now scrolls from the keys too. F7 switches to MODERN's and back; both show the same results. After a co-op
  mission each player's MechWarriors have a tab.
- **Redux HD.** After a co-op mission NEXT MISSION is at the right, where a campaign's is, and Enter presses it. DONE is
  beside it.
- **Redux HD.** CLASSIC's lists scroll by pressing the mouse wheel and moving the mouse, and by a finger on a touch
  screen, as MODERN's do: BRIEFING's orders, chat, READY AREA and weapons, PURCHASING's, the 'MECH BAY's, the room's
  chat and MATCH OPTIONS, and LOAD MAP's. The wheel scrolled them only as it turned, and a finger only by the scroll
  bar; dragged on a list, it picked up the unit under it. A finger moved sideways, or held still a moment, still picks
  a unit up.
- **Redux HD.** CLASSIC's pictures of a 'Mech or a vehicle show its damage as it is now. PURCHASING kept the first
  picture it drew of one in the inventory, so a 'Mech since repaired still looked damaged there. SELL BATTLEMECH and the
  other boxes like it leave more room between the picture and the name.
- **Redux HD.** REFIT ALL in CLASSIC's 'MECH BAY offers to buy the parts you have no spare for from the store, at the
  price it names, as MODERN's does; a part the store is out of comes off, as it says. CANCEL leaves everything as it was.
  With nothing to buy there, or too few points, it asks what it always did: whether the damaged parts come off.
- **Redux HD.** In CLASSIC's 'MECH BAY one press on a 'Mech you haven't picked works its REPAIR ALL, REFIT ALL, sliders and
  weapon list, and one drag moves it, its MechWarrior or a weapon. The first press used to pick the 'Mech and do nothing
  else, and with a vehicle too. The right button's first press still only picks.
- **Redux HD.** In MODERN's 'MECH BAY a right-click in a 'Mech's payload never sends the 'Mech to the INVENTORY. On a
  component it takes that one out, even if you hadn't picked the 'Mech; beside the components it does nothing. Before, a
  click on a heading or on another 'Mech's component sent the whole 'Mech, and so did one around the repair bars. A drag
  does the same: from a component it takes the component, never the 'Mech. The 'Mech moves by its name and its picture, as
  in CLASSIC.
- **Redux HD.** In MODERN's BRIEFING a press on a teammate's 'Mech or vehicle shows its loadout along the foot, as
  CLASSIC's does, in a match and in co-op. Before, it did nothing. The payload's weight and COMBAT EFFECTIVENESS there are
  the 'Mech's as its player outfitted it, in CLASSIC too: they were its variant's as sold.
- **Redux HD.** MODERN's BRIEFING lists a vehicle's weapons and equipment, as CLASSIC's does.
- **Redux HD.** A co-op campaign's BRIEFING lists the battle's own objectives, time limit and fire support, as single
  player's does. It listed those its text names.
- **Redux HD.** CLASSIC's room draws ALL and CAMPAIGN as it draws I.S., CLAN and LOAD MAP beside them. Without the HD
  art, ALL's corners were magenta and both buttons were blurred; with HD ART on and no HD pack, both were HD alone.
- **Redux HD.** The menus draw sooner on a PC drawing without its graphics card, most of all with HD art on. Every
  picture's pixels were blended one by one, opaque and clear ones too. The picture is the same.
- **Redux HD.** Without Vulkan, a box with round corners in the menus could have a thin gap across it.
- The store sells every part a purchase list names (OB-292). The original listed only the 50 parts placed first in the
  game's sort file, so a fan pack's new weapons (LosTech's Thunderbolt and Clan LRM-15) were never on sale.
- Every spare part you hold has its own INVENTORY row (OB-293). The original numbered the rows up to the count of
  kinds, so a part outside the sort file's places, or one past that count, shared the first row.
- **Redux HD.** The room's line about an update reads "Version 0.9.5 is out". Before, it read "Is out", as the points in
  the version's number were taken for a sentence's end.
- **Redux HD.** The main menu cuts a fan campaign's long name short of UPDATE. Before, the button was drawn over it.
- **Redux HD.** A skipped version's game files come once you have that version all the same. Before, it played the old
  files until the next version came out.
- **Redux HD.** UPDATE says when a version's game files wait for you to start Redux HD yourself, as a launcher's start is
  too short for them, and what has kept them out at three starts. Before, the old files played and nothing was said.
- **Redux HD.** UPDATE says when a version's installer waits for you to start Redux HD yourself, and which version it is,
  a newer one out or not. Before, a launcher's start offered the update again.
- **Redux HD.** An update every player needs no longer offers SKIP when it's one to download in the browser. Skipping it
  did nothing: the next start showed it again.
- **Redux HD.** On a Mac, an update leaves the programs of a Windows Redux HD in the same folder alone. Before, the 1998
  MCX.EXE and editor went in their places.
- **Redux HD.** A version that came in without its game files, as when the game stopped midway through the update, brings
  them by itself. Before, you had to install it again.
- A button that turns gray while you hold the mouse on it, as an order's does when its unit is lost, lets go of the mouse
  (OB-315). In the original, and in 0.9.4, it kept the mouse, and you could click nothing else for the rest of the
  battle.
- **Redux HD.** A click just under a short scroll thumb, as a long chat's in CLASSIC's menus, scrolls down (OB-320). In
  the original, and in 0.9.5, it scrolled up. The thumb dragged to the foot of its track shows the last line, however long
  the list. Before, a very long one stopped short of it.
- **Redux HD.** A mouse button you hold in the battle as MENU, a question or another program comes up does nothing there.
  Before, and in 0.9.4, your selected units set off for the spot under the mouse, a box you were drawing picked its units,
  and a strike you were aiming was called. The strike waits for you to pick its target again.
- **Redux HD.** In a match, the view stays where it is while another program is in front. Before, and in 0.9.4, it
  scrolled on to the edge of the map if you had left the mouse at the edge of the window.

### Mission Scripts

- A mission's countdowns stop while the game is paused, and go on with the time they had left (OB-295). The original's
  ran on, so a long pause in one of the 11 campaign missions that have them could lose you the time to act.
- **Redux HD.** They stop too while another program is in front, as the single-player battle does.
- A countdown that ends never holds the battle for a frame, and two that end together each go off once (OB-296). In the
  original, the battle stood still for a frame as the last one ended, and whether it did hung on the interface's timers.
- A weapon that a 'Mech's file puts in none of its critical spaces, as some fan campaigns' do, fires from the same place
  each time (OB-297). The original read past the 'Mech's body for it, so its shots could leave from anywhere on it.
- The move, run and jump arrows point from the units you have in play (OB-303). The original also counted a selected
  lance's 'Mech you had yet to find, as in "Escort Raven 'Mech to safety", or its lost leader, so the arrow could point
  the wrong way round.
- All four lances take an order when they are picked by their keys (OB-068). In the original the last one picked, if you
  had made it with MAKE LANCE, lit up and stood where it was.
- The 'Mechs of a lance you break up with BREAK UP LANCES take your next order (OB-311). In the original they stayed
  picked, but nobody moved until you picked them again.
- A 'Mech you have yet to find isn't picked with its lance, and waits where it is once you find it (OB-304). In the
  original it took the lance's orders while it hid, its waypoints drawn across the map, and set off for them as you
  found it.
- A lance you made with MAKE LANCE that has lost a unit jumps wherever those left of it can (OB-317). In the original,
  and in 0.9.4, its wrecks had to reach too: with a 'Mech lost nearly every jump was refused, and with a vehicle lost all
  of them. With way points queued, a jump given without Ctrl now counts from where its 'Mechs stand, as it does for ones
  picked one by one; before, the lance's counted from its last way point, as a queued jump's still does.
- 'Mechs given a jump way point together each land on a spot of their own around it, as they do for a jump given now, and
  no longer hurt each other landing (OB-329). In the original, and in 0.9.7, only a multiplayer guest's did; in single
  player and for the host they all came down on the same spot. A 'Mech with no free spot near the point stays put.
- A running Thor's or Uller's shots leave from its guns, and shots at its legs reach them (OB-305). The original's files
  have the running Thor's guns and legs 120 units up, twice its height, so its shots started in the air over it and those
  at its legs passed over it; the Uller's guns were all on its left side and its legs off to the left of it. One frame of
  a Hollander's arm, 310 billion units up, is put right too.
- An aiming JagerMech's shots leave from its gun barrels (OB-306). The original raised its arms to aim but showed its shots
  coming from where they hang, at its knees. Only what you see moves: every shot still lands when and where it did.
- A PPC's bolt leaves from the end of its gun at any frame rate (OB-318). It is drawn as a string of streaks, the first
  after a frame's flight: clear of the gun at the original's 15 frames a second, half back over the 'Mech at 60 or 120.
  Only what you see moves.
- A prison filled by a script in a mission without pilots is left empty instead of holding an invalid pilot.
- Pilot wounds past 6 no longer read past the wound table.
- An unterminated string, or a character above 127, no longer runs past the script compiler's buffers.
- The script debug log stops when it is full instead of overrunning memory.
- In Gold's mission to capture seven Salvage Rigs, an escort whose rig is captured goes on to the next rig and then
  leaves, as its orders say. The original's script asked after units that don't exist, so the escort stayed by the
  captured rig.
- In Operation 3's second mission, Major Piotrev's lance comes two minutes after you take a repair bay or damage an
  industrial complex, whatever happened to the turrets' power (OB-319). The original timed the lance and the turrets'
  outage with one countdown: a bay taken within about a minute of the power brought the lance in seconds, and the turrets
  stayed off longer than the 70 seconds meant.

### Multiplayer Fixes

- A sixth player no longer breaks the player lights in the network lobby.
- A message from an unknown player no longer crashes the game.
- Session and player names are always terminated, and unused message bytes are cleared instead of sent as garbage.
- Message timing no longer breaks every few minutes on modern PCs, whose timers count much faster than 1999's.
- Other players can no longer write files on your computer. The original's file transfer, which the game never used,
  is gone, and a mission name another player sends must name a file inside the game's folders.
- Only the host (and the game's server) can run the game: set up and start the session, change teams, resource
  points, tech bases or the mission, start or end the scenario, and send the battle's updates. The other players send
  only their own check-ins, orders, groups, artillery and units, and can't act for someone else.
- A message that names units, slots, targets, map cells or events the game doesn't have is dropped. In the original it
  could crash the game or overwrite its memory.
- A unit firing more shots than one update message holds no longer sends its first shots twice and its last ones
  never. The other players' games replay each shot once, so the weapons' ammunition and reloading stay as the host's
  (OB-277).
- A Mobile Artillery, a Fuel Truck, an Elemental Carrier or a mod's own vehicle can now be dropped in a match. In the
  original, the other players' games ended with an error as it was placed, or showed an APC instead (OB-331). In Redux HD's
  co-op, the other players see the vehicle too, and a campaign's own 'Mechs and MechWarriors as themselves on DEPLOY.
- A vehicle the game has no damage picture for (an Ordnance Truck, the civilian cars) no longer ends the game when a
  player fields it: its place on the bar shows none (OB-333).
- An AeroSpace Spotter told to guard no longer ends a match as it reaches an enemy: it calls its strike, as in single
  player, without using one of its player's (OB-332).
- A unit placing itself by a target exactly 157.5 degrees to its right (to back away, or to call a strike) no longer ends
  the game with "Bad Relative Position in Tactic." (OB-334).
- A critical hit from the host's game now marks its component hit on the other players' games too, so destroying its
  body location later doesn't hit the component a second time there. In co-op this set off a second ammunition
  explosion on a guest's game and killed a pilot the host's game kept alive (OB-279).
- A turret's shot that misses now lands by its target on the other players' games, as on the host's. Before, they saw
  every laser or cannon shot that missed fly off toward the middle of the map (OB-012), and never saw a missile volley
  that missed (OB-286).
- Searching for a host by address lists only that host's game. Before, any machine that answered could show up in its
  place.
- A message too big for the receive buffer is dropped. In the original it stopped every later message from arriving.
- Every guaranteed message a player's game sends in one frame is taken in the next. The original took 40 from each
  player a frame and left the rest to be sent again 1.5 seconds later, so they arrived late, and another burst in that
  time could drop the player from the game (OB-282).
- A train car that sets off a mine now spends the same mine on the other players' games as on the host's. The original
  told them the other side's for a car of the Inner Sphere's or of neither side, so their games lost that mine and kept
  the one that had gone off (OB-289).
- The mines an artillery strike sets off now go off once on the other players' games, where they did on the host's. In
  the original each went off twice there, the second time off to the side (OB-290).
- A host can no longer make the other players' games quit by announcing more players than a session holds: the extra
  player is left out.
- The host turns away floods of connections, drops connections that never join, and answers only so many LAN searches
  each second, so it can't be used to flood another machine.
- The host takes one player from each joining computer, with a name its messages can carry, and passes on no message
  bigger than the game's own. Before, one computer could fill the room with players, add one every game left out, or
  send messages big enough to get a slower player dropped.
- An in-mission chat message too short to hold its text, or from a player who has just left, no longer crashes the
  game.
- A 'Mech's jump lands no farther than its jump jets reach (OB-307). The original checked only a jump ordered for a
  single 'Mech, so a lance's jump or a queued one went clear across the map: the "jump cheat", which its 1999 patch
  only reported to the other players. In a match, the host's game decides for everyone.
- A vehicle's card shortens a name too long for its lance's plate (Ammo Trk, Artlry Ldr), as the game's own Mbl Artlry
  (OB-308). The original wrote 14 of them past the plate, cut off at the card's edge (Ammo Truc).
- The command palette's arrow shows the palette open when a mission starts with it open (OB-310). The original showed it
  closed until the palette was closed and opened again.
- **Redux HD.** The game that takes a match over from a host that dropped out no longer sends every battle update it
  hadn't sent since the match began, one a frame, before settling into the usual few a second: ten minutes in, that
  was an update every frame for up to 12 seconds (OB-194).
- **Redux HD.** A map with no time limit (Arena, Capture Base, Many Bases, Swamp Rat and others) no longer shows the
  time limit of the map loaded before it in the room, for the host and the other players. The battle always played by
  its own mission's limit (OB-195).
- **Redux HD.** In a match's briefing, a unit dropped on one of your own filled slots and refused as too heavy no longer
  leaves the unit that was there in the other players' drop. It leaves the drop on every machine, as it always did on
  yours, so the match starts with the same forces everywhere (OB-199).
- **Redux HD.** In a match's briefing, a vehicle in the drop taken out of the force on the 'MECH BAY leaves the other
  players' drop too. The original told them only of a 'Mech, so their games kept the vehicle and the match started with
  different forces (OB-198).
- **Redux HD.** The host checks that every player has the same mission and game data as its own, so players whose
  files differ no longer start a match that drifts apart. The original only checked that the mission file was there.
  Each game sends a hash of the mission's files (its scenario, script, map and purchase list) and of the data every
  match plays by (the game system, components, objects, pilots, units and scripts), as the game finds them, loose files
  first; never the art, sounds, movies or HD pack. A player whose data differ is named on the session screen and the
  mission isn't loaded, as for a player without the file. A player whose game sends no hash (an older one) is named
  and plays. On the release's own maps, a leftover file in the map's folder that the game never reads doesn't count.
  Every file that a script's includes lead to does, whatever its ending.
  When both games have the same release, the session screen names the files that differ instead of saying to update.
- **Redux HD.** A host that drops out of a match just as the battle updates' numbers come round from 65,535 to 0
  (about every 44 minutes with 256 units) no longer leaves another player's units standing still for the rest of it: a
  game that missed the old host's last update takes the new host's (OB-274).
- **Redux HD.** On a Mac with no internet connection, INTERNET now says so. Before, it said the games list wasn't
  answering.
- **Redux HD.** When this version is too old to play online, INTERNET always says to update. Now and then it said the
  games list wasn't answering, and only a later try said to update.
- **Redux HD.** When INTERNET says to update, or that this copy is blocked, MechCommander Online's rooms can't be joined
  from it either. One picked just before could still be. INTERNET says it too when that was only told as a game was
  hosted or joined, and still does when it's left and opened again.
- **Redux HD.** A MechCommander Online room whose joining is called off no longer shows for a moment.
- **Redux HD.** A match whose other team has left in its planning no longer starts a battle against no one, whose
  loading divided by its players. When everyone left presses BEGIN MISSION, they go back to the room, the host's picks
  kept.
- The last hits and kills before a match ends count on every player's game. The host sent the match's end ahead of those
  it still held, so a guest's results could miss them.
- A missile flight shot down whole still spends its round on the other players' games, whose ammunition count ran ahead
  of the host's.
- An ammunition truck reloads its unit on the other players' games too, and doesn't repair it there.
- **Redux HD.** A co-op player leaving in battle no longer earns the others a bigger bonus for dropping light. It's
  counted from the units that dropped.
- **Redux HD.** What any co-op player captures is captured on every player's game. For everyone but the host it stayed
  the enemy's and still to capture, and the next try was refused as if an enemy were too near. Only the host could use
  a captured repair bay.
- A mission that ends while a slower player's game is still starting it no longer freezes that game. Its results come up.
- **Redux HD.** Your copy of a co-op campaign, played on apart from the host's, is always backed up before the host's
  takes its place, even when the host's has been saved more often.
- **Redux HD.** A co-op host leaving during the planning ends it for everyone, each player with the campaign as last
  saved. With two guests left, their planning stayed up with no one to answer it.
- **Redux HD.** A co-op player who is ready can press Begin Mission again to pick again, until the mission starts. A
  player ready with all the mission's weight left a teammate none to drop, and neither could start or change anything.
- **Redux HD.** Co-op players shopping at the same time no longer buy what another has just bought. A Buy window whose
  stock or price has changed offers the thing again, a 'Mech bought is always the variant the window showed, and a refit
  whose parts are gone asks again before it takes a weapon off.
- **Redux HD.** A co-op mission's win is saved and sent to every player as the results come up, so a guest who leaves
  them before the host has it in their copy of the campaign.
- **Redux HD.** A co-op mission's results list the salvage under the name of each player who got it, the same on every
  player's screen. They had no salvage list.
- **Redux HD.** A player who left a match stays on its results, with their kills, under their own name.
- **Redux HD.** A co-op player's vehicles, and 'Mechs that are alike, stay in order when the campaign is loaded. The
  vehicle that was dropped is the one used up, and the one picked of two alike is the one sold.
- **Redux HD.** A co-op mission goes on when the only other player leaves it. The host plays on and commands their units
  too, where the mission ended for both.
- **Redux HD.** Winning a co-op campaign's last mission keeps the win. The campaign is saved as won, with the mission's
  results, before the ending plays, and shows as Won in the list of campaigns.
- **Redux HD.** A co-op win counts for every player or for none. When one player's results couldn't be read, the
  campaign moved on and that player lost what the mission earned them. Now it stays at the mission for everyone, and the
  other players' chat says the host couldn't save it. SAVE AGAIN tries the whole win again, with the 'Mechs the mission
  hands over, which the second try left out.
- **Redux HD.** In a co-op room, the host's button that gives an absent player's seat to a newcomer names who is
  replaced ("Replace Kestrel") and asks first, saying that the newcomer takes over the seat's 'Mechs, pilots and RP. It
  read "Seat 3" and was done at once. If they come back before the host answers, they keep their seat.
- **Redux HD.** In a co-op campaign every player starts with the campaign's full starting resource points, and three
  players who finish a mission earn 40% of its points each. A share of each left three players short of what one player
  or two could buy.
- **Redux HD.** A co-op player with no 'Mech and MechWarrior left to field after a won mission, nor the points to repair
  or replace them, is given enough for the store's cheapest 'Mech and MechWarrior. The chat tells everyone.
- **Redux HD.** A co-op guest's move of a MechWarrior between 'Mechs is for the one they saw. When the host had refused
  the move before it, another MechWarrior could be moved instead.
- **Redux HD.** A co-op guest's copy of the campaign has everything the host's has when two players shop at the same
  moment. The host's own last purchase could be missing from it.
- Selling a 'Mech or vehicle when more than 256 are stored sells the one picked. It could take the first one away.
- **Redux HD.** A co-op player whose copy of the campaign couldn't be saved is told so in the chat and plays on, and the
  next save is tried as usual. Only the game's log said so.
- **Redux HD.** Pausing a co-op mission stops all of its script's timers. Those set by the script itself ran on through
  the pause.
- **Redux HD.** A co-op player's buys, sales, repairs and force changes always work on the 'Mech, vehicle or MechWarrior
  picked. Each has its own number in its player's company, so one sold or repaired while the host is still answering is
  never another of the same kind, and a repaired 'Mech keeps the damage it came back with. Campaigns saved before this
  open as before. Everyone in the room needs this version.
- When the last player who isn't ready leaves during the planning, the others go on without them, where they stayed
  locked in it.
- A player who isn't the host can eject, power up or power down a whole lance from its icon, and a unit taken out of a
  lance no longer follows the lance's orders. The host never heard of either. The rest of the lance goes on with its
  orders.
- **Redux HD.** A match's Renegades set off Team 1's mines as well as Team 2's.
- Repairs in a match give a unit the same armor and ammunition on every player's game. The other players' games could
  fall short of the host's.
- A used-up repair bay stands on every player's game, as on the host's, where it fell on the others'.
- **Redux HD.** A co-op room goes on with its campaign when its host leaves. The next player hosts it from the last save,
  everyone keeps their seat, and the host who left finds theirs on coming back. The room stayed up with no campaign in
  it, and nobody could begin. A player left as host before having a seat or the save goes back to the list of games,
  told why, and the room passes to the next.
- **Redux HD.** In a co-op campaign a 'Mech or vehicle bought and sold before the next mission pays back what it does in
  single player. It paid back much less. A 'Mech's repair sliders stay where they were left too.
- **Redux HD.** Repairs work in a co-op campaign under CLASSIC. Its 'MECH BAY's sliders, REPAIR ALL and REFIT ALL did
  nothing there.
- **Redux HD.** A co-op host who leaves their room can host an ordinary match next. Its players were all put on one team,
  and it could never begin. A player who leaves a co-op room and comes back gets their seat each time, not only once.
- **Redux HD.** In a co-op campaign a 'Mech's damaged and whole copies of one weapon stay apart. Taking out two quickly
  could lose the whole one, and a part picked up and let go could put the damage in the other arm on one player's game.
- **Redux HD.** When a co-op host leaves the room, the next host carries on from the host's own last save, never from
  their own copy of the campaign. It could take the shop, or the whole campaign, from a copy that only looked the same.
  It also carries on, or says why not, when the host leaves while the room is still loading.
- **Redux HD.** A new co-op campaign keeps a player's seat if they leave the room before the first mission. The next
  player to join was given it, and the first came back to another.
- **Redux HD.** A co-op host on the CLASSIC screens keeps what they're carrying and their purchase window when another
  player's order comes in. If the other player took the last one meanwhile, the host's buy says so.
- **Redux HD.** A co-op mission's results show the campaign's, as single player's do: the objectives (with the tonnage
  bonus), the RP each player earned and their own MechWarriors' gains and promotions.
- **Redux HD.** A co-op mission's briefing and results are headed as single player's: the operation, the mission's
  number in it and its name, not the room's.
- **Redux HD.** In co-op, the remade MECH BAY lists the weapons of a player's stored 'Mechs, as in single player.
- **Redux HD.** In co-op, a captured building stays captured, as in single player. It could be captured again, as in a
  match.
- **Redux HD.** The raised unit limit (200 'Mechs and vehicles) holds in matches and co-op too, not only in single
  player.
- **Redux HD.** A co-op mission plays as single player's, whatever a match before it chose: the mission's own weather
  and time of day, with artillery, sensors, probes, mines, every weapon and the drop's tonnage limit. A REMATCH keeps
  the room's choices.
- **Redux HD.** In co-op, a MechWarrior killed in a mission stays recorded as killed when the campaign is read back
  from its save: on a guest's game, after a restart, or when another player takes over the room.
- **Redux HD.** A co-op room shows all three seats from the start. Before, it showed two and added the third once a
  second player sat down.
- **Redux HD.** A saved co-op campaign keeps all its weapons when hosted from a room whose MATCH OPTIONS ban some.
  Before, the banned weapons were taken off every player's 'Mechs and vehicles as the campaign loaded, and the save
  kept them off. The bans stay the host's for their next match.
- **Redux HD.** A co-op guest's results show their MechWarriors' skill gains, promotions and RP as the host's game
  awarded them, which is what the campaign saves. Before, the guest's game worked them out itself: it could show
  smaller gains, and a different RP share if a player left just as the mission ended.
- **Redux HD.** A co-op guest whose host's NEXT MISSION room never comes back no longer carries the campaign into the
  next game they join. Before, if that game's host then left, the game took its room for the campaign's and left it.
- **Redux HD.** A co-op guest's spare part fitted on the remade MECH BAY leaves the spares at once. Before, it stayed
  there until the host answered, so quick clicks could fit the last one twice and then take out the wrong copy of a
  weapon.
- **Redux HD.** In a room hosted from the menus, a player whose launcher started their game (MechCommander Online's)
  plays with everyone who joins after them. Before, the two never saw each other's chat or units, and in the battle
  the units on both their screens could stand frozen.
- **Redux HD.** A co-op player who joined from the menus goes on with the others when the host's launcher started the
  host's game and the host presses NEXT MISSION. Before, they waited on their results for good. A guest's NEXT MISSION
  also goes from the results once the host has left.
- **Redux HD.** A player who keeps the game's folder inside the user folder can join MechCommander Online's rooms.
  Before, the game data there was counted twice, and never matched a room's.
- **Redux HD.** The code shown in a room hosted from MechCommander Online's launcher lets a friend in from
  INTERNET. Before, their game couldn't connect. The friend needs this version, not the host.
- **Redux HD.** A co-op mission's chat no longer says who called an artillery strike, a sensor probe or a camera drone.
- **Redux HD.** The chat of every match's planning and battle starts on ALL, in both interface styles. Before, MODERN's
  planning started on TEAM: a MODERN player who typed plans to the team by habit now has to pick TEAM.
- **Redux HD.** TEAM can be picked in the room, the planning and the battle only while someone else is on the player's
  team. As the last of them leaves, it goes back to ALL, and a line half typed for the team goes with them. Before, such a
  line showed as said and nobody got it.
- **Redux HD.** A line said to the team while planning a match a launcher set up (`-matchmap`) goes to the team alone.
  Before, CLASSIC's BRIEFING sent it to everyone, the other team too.
- **Redux HD.** A line typed for the team and not sent is that team's alone: the host taking its player off the team, or
  putting them on the other, empties the chat's box. Before, Enter said it to everyone, or to the other team.
- **Redux HD.** A line entered in the moment before a room has given a player their number stays in the chat's box. Before,
  a launcher's game showed it as said, and nobody got it.
- **Redux HD.** A line of chat is one line in one colour, of at most the 255 characters a player can type, whatever a
  changed game sends as one. Before, it could colour its words, or add a line that read as another player's.
- **Redux HD.** The chat's line telling a co-op host that a player is back and keeps their seat has the name as the seats
  show it. Before, an accented letter in it was two others in CLASSIC, and a changed game's name could colour the line.
- **Redux HD.** A match a launcher set up is played by the teams the launcher named. Before, a player the host had put on
  the other team while waiting in the room was on both: they got what that team said to its own, and that team's points
  were shared among one player more.
- **Redux HD.** CLASSIC's MULTIPLAYER CHAT tab no longer blinks, after F7 from MODERN with MATCH OPTIONS in front, for
  lines MODERN's room has shown.
- **Redux HD.** A match goes on without a player who leaves its briefing, for players whose launcher started their game
  too, while each team still has a player. Before, their games closed.
- **Redux HD.** With a fan campaign under way in single player, a match's next room (by REMATCH, or hosted or joined after
  its results) plays the game's own files. It read the campaign's, and the other players' files didn't match them.
- **Redux HD.** A match's results no longer offer REMATCH when the host's launcher started the host's game. It never came,
  as that game ends after its match.
- **Redux HD.** A co-op player whose host leaves while the mission loads is told so, and goes back to the list of games.
  Before, their game crashed.
- **Redux HD.** A player who loses the connection, or whose host closes the game, just as a mission starts to load is
  told so, and goes back to the list of games. Before, their game crashed.
- **Redux HD.** A co-op player whose host leaves the planning as the connection is lost too goes back to the list of
  games, told who left. Before, they were sent to the main menu.
- When a match's host leaves while the battle loads, the others play on. Before, nobody's units moved. A map's own
  Elementals no longer end the next host's game as it takes over, in the battle too.
- **Redux HD.** Two players joining a co-op room at the same moment both get their seats. Before, one could be left
  without.
- **Redux HD.** In an internet co-op game, a player let in from MechCommander Online goes on with the others at the
  host's NEXT MISSION, if everyone who joined from the menus has this version too. Before, they stayed behind on their
  results.
- **Redux HD.** A co-op room stays open at the host's NEXT MISSION or REPLAY MISSION, if everyone in it has 0.9.3 or
  later: the players go straight from their results to it. Before, it closed and opened again, and everyone had to join
  it again.
- **Redux HD.** A co-op host who cancels the check of the others' files can choose the same campaign again. Before,
  choosing it did nothing, and the room couldn't start.
- **Redux HD.** When the last player let in from MechCommander Online leaves the room, the host can let others in at
  once. Before, not until a battle had been played.
- **Redux HD.** A host who leaves an internet room with only MechCommander Online players in it closes its room there
  too. Before, it stayed, and kept the host out of the other rooms there.
- **Redux HD.** The 'Mechs and vehicles of a player who leaves a match's planning go to a teammate as the battle starts,
  as those of one who leaves the battle do. Before, they stood on the field, no one's.
- **Redux HD.** Buying, fitting and repairing between co-op missions no longer make the game hitch, whoever does it.
  Before, each change by any player had every game save the campaign to disk, sent that player's whole company to
  everyone, and had their games read it and the shop again.
- **Redux HD.** A co-op player who comes back to the room after the host's RESTART was called off gets their seat again.
  Before, and in 0.9.4, they waited for one that never came, and nobody could START until they left and joined again.
- **Redux HD.** A co-op player whose launcher started their game has NEXT MISSION on their results too, which waits for
  the host's. Before, they had DONE alone, which closes their game.
- **Redux HD.** Hits, movement and turrets show as promptly in a match whose host's launcher started the host's game as
  in one hosted from the menus. Before, a hit could show up to 0.75 seconds late there, and 0.33 in the others.
- **Redux HD.** After a co-op game is left, the main menu no longer shows RETURN TO GAME and SAVE GAME for its campaign.
  Neither did anything.
- **Redux HD.** A player removed from a MechCommander Online room during its match is told who removed them. Before,
  they could be told that the connection was lost.
- **Redux HD.** A damaged co-op campaign with a 'Mech, vehicle or MechWarrior the game can't read is refused. Before,
  opening it, or getting it from a room's host, ended the game.
- **Redux HD.** A room or player named with accented letters shows on INTERNET with the plain ones: José as Jose.
  Before, another letter showed in their place.
- **Redux HD.** A player whose HOST GAME failed can join another's game after it. Before, their game took itself for
  that room's host.
- **Redux HD.** A co-op room whose CHANGE fails stays on the campaign it plays, and a new one it couldn't start isn't
  kept. Before, it took the other campaign with the old one's mission, and could start it.
- **Redux HD.** A co-op player who loses the connection and joins again at once sits in their own seat. Before, they
  got another seat, or waited for the host to seat them.
- **Redux HD.** A player whose own room once came back from an update can follow another host through one. Before, their
  game looked for their old room by its name, and never found the host's.
- **Redux HD.** An internet game whose host drops in the battle stays listed as in battle, on its map. Before, it was
  listed as an open room with no map, which nobody could join.
- **Redux HD.** RESTART in a room no longer crashes the game when a name in it has an accented letter saved by 0.7.3 or
  older. A long name with an emoji at its end is no longer cut in the middle of it.
- **Redux HD.** An internet game that is on MechCommander Online too no longer opens a second room there while its
  players plan the battle or load it.
- **Redux HD.** A co-op room hosted by RETRY, after it couldn't be the first time, plays the campaign picked for it.
  Before, it was an ordinary match's room.
- **Redux HD.** A player left hosting a MechCommander Online room comes back to it from an update where the others look
  for it. Before, it came back as another room, which they couldn't find.
- **Redux HD.** A launcher's match on a fan map starts with the points the map's room would. Before, a map whose file
  gives a team none left that team nothing to buy with.
- **Redux HD.** A player has one seat in a co-op campaign. Before, the host could give another to a connection its player
  had lost, or to another computer with a copy of the same user folder.
- **Redux HD.** An internet room that comes back from a match's planning is listed as open after it's left to a player
  whose launcher started their game. Before, it was listed as in battle, and nobody could join.
- **Redux HD.** The game's memory no longer grows by half a megabyte with each rematch.
- **Redux HD.** A player whose RESTART into an update was called off, as when the host's START came first, has RESTART
  again in the rematch's room and in the next one they join. Before, they had none until they closed the game.
- **Redux HD.** A co-op host's RESTART waits for a player still on the last mission's results. Before, that player could
  be told that the connection was lost.
- **Redux HD.** When the host's game crashes on a match's results, the next player hosts the rematch, with the host's
  match options. Before, REMATCH waited half a minute for the host, then gave up.
- **Redux HD.** When the host leaves during a match's planning, or as its battle loads, the host's match options stay in
  force after it, as they do when the host leaves the battle. Before, the next host's own came back.
- **Redux HD.** A co-op player's results have only DONE once the host's game has crashed. Before, NEXT MISSION went on
  waiting, with nobody left to go on with the campaign.
- **Redux HD.** A co-op player who presses DONE leaves, even if the host presses NEXT MISSION a moment later. Before,
  their game could follow the host into the next mission's room. Their own NEXT MISSION goes as they press DONE.
- **Redux HD.** A match's results keep REMATCH when the host, back in the room first, picks a co-op campaign there.
  Before, it became NEXT MISSION, and waited for the host.
- **Redux HD.** When the host of a rematch's room restarts into an update and opens it again, the room starts afresh.
  Before, the players back in it saw the host as still on the last match's results.
- **Redux HD.** A READY pressed just as the host leaves no longer reaches the host of the next room its player joins.
- **Redux HD.** A player hears the host's REMATCH, REMOVE or LEAVE even when the host's game goes at once after it.
  Before, a game that got both together said only that the connection was lost, and wasn't taken along to a rematch.
- **Redux HD.** On a Mac whose firewall is set to block the game, joining or hosting an internet game no longer closes the
  game without a word.
- **Redux HD.** A player removed from an internet game stays out of it even if the host's connection to the games
  service was down just then. Before, they could join again as soon as it was back.
- **Redux HD.** When the host's game goes just as it starts a battle, a player who hadn't had the start yet has it from
  the new host. Before, they could wait for it for good.
- **Redux HD.** A match's room stays open from one match to the next, if everyone in it has this version and joined from the
  menus. REMATCH takes each player back to it at once, and when the host leaves, the next player has the room. Before, it
  closed as the match ended, and the host's REMATCH opened another for the others to follow into.
- **Redux HD.** A match goes on when a player's game crashes just as the host presses START, and the chat says who left.
  Before, the others were sent back to the main menu.
- An order you give in another player's match that is over at once, such as a move to where the unit already stands, no
  longer leaves its marker on your map until the unit's next order (OB-316). In the original, and in 0.9.4, it did.
- **Redux HD.** A jump you queue at the end of a long walk in another player's match is made once the 'Mech gets there.
  In 0.9.4, the host measured it from where the 'Mech stood as you gave the order: too far from there, it was never made,
  and its marker stayed on your map.
- **Redux HD.** The waypoints you queue for a unit you were handed by a player who left stay on your map until the unit
  gets to them. In 0.9.4, they all went from it as the unit set off for the first.
- **Redux HD.** A match ends for everyone when its host ends it and goes at once, for a player whose game was held up too.
  Before, that game could go on with the battle alone, or say in a match of two that the losing side had won.
- **Redux HD.** A player the host takes off a team in a rematch's room stays off it when another player comes back
  from the results. Before, both went back to the teams they had played on.
- **Redux HD.** A player whose room opens just as the rematch starts without them is told that it has started. Before, they
  were told that the connection was lost.
- **Redux HD.** In a rematch's room, a team's points and weight count only the players the room shows on it. Before, a
  player moved while others were still on the results, or just as the host left, could count for both teams.
- **Redux HD.** Two players with the same name keep their own teams when a match goes back from its planning to its
  room. Before, they could change teams.
- **Redux HD.** RESTART in a room waits until the rooms of those who need to know have opened again after a match: every
  player's for the host's RESTART, the host's for a player's. Before, a player could be told that the connection was
  lost, or come back to a room that hadn't kept their place.
- **Redux HD.** When a rematch's room is left to a player still on the results, the others' screens stay as they are
  when someone joins, and its new host has RESTART. Before, everyone was shown the room again.
- **Redux HD.** On Windows, a player whose game a launcher started comes back to their own place after RESTART. Before,
  the room took them for a new player.
- **Redux HD.** A player who gets to a rematch's room just as its host's game goes is told that the connection was lost.
  Before, their REMATCH opened a room with no host.
- **Redux HD.** A player away for an update keeps their place in the room when its host leaves meanwhile. Before, the next
  player to join could be given it.
- **Redux HD.** When the host leaves a match's results, REMATCH waits for as long as the next host may wait for the other
  players. Before, it could give up after half a minute, with the rematch's room about to open.
- **Redux HD.** A player whose game a launcher started has no RESTART in a room its host has left to them: the update
  installs after the match. Before, RESTART closed the room, and nobody could come back to it.
- **Redux HD.** A player taken out of one room because their game had stopped answering can play in the next one they
  join. Before, their game took in nothing said there until it was closed.
- **Redux HD.** RESTART in a room you host on the internet shows once the games service has the room. Before, one pressed
  sooner did nothing, and no room had RESTART after that until the game was closed.
- **Redux HD.** A player whose launcher starts their game into a room that is full is told so. Before, they were told only
  that the connection was unsuccessful.
- **Redux HD.** A player the host moves to the other team and straight back counts for the team the room shows, in
  everyone's game. Before, they could count for both, and a player alone on a team had half of its points and weight.
- **Redux HD.** A line to your team goes to your teammates and nobody else. A player on no team in a match's planning keeps
  the line in its box until they pick ALL. Before, it went to everyone.
- **Redux HD.** A launcher's match isn't started when a player has left since they were asked about its map, and the
  others stay in the room. Before, it was started without them, and the other players' games refused it.
- **Redux HD.** When a player leaves just as a launcher's match starts, the others still go into it. Before, their games
  could stay in the room while the host planned.
- **Redux HD.** A launcher's match asks a player who has only just joined about its map too. Before, it could wait for an
  answer to a question they never had, then give up.
- **Redux HD.** What a player waiting in the MechCommander Online room says just before they leave shows in the host's
  room. Before, it could be lost.
- **Redux HD.** A match starts even when another player's game has loaded before the host's begins to, as when the host
  holds the window's title bar. Before, everyone waited at LOADING for good.
- **Redux HD.** When the host's game goes just as everyone is told to load the battle, a player who hadn't heard it is
  told by the new host. Before, everyone waited for them at LOADING.
- **Redux HD.** A co-op player paused by the host in a mission's first moments is let go when the host's game goes. Before,
  their mission stood still for good.
- **Redux HD.** A player whose launcher started their game is told when the host is lost as the match loads, and OK closes
  the game. Before, the message went with the loading screen and left them at a menu.
- **Redux HD.** A player whose launcher started their game reads the host's name as typed when the host is lost in
  battle. Before, it was all in small letters.
- **Redux HD.** The briefing and the loading screen of a launcher's match name every player in it. Before, one who had
  joined just before it started was missing.
- **Redux HD.** When the host leaves a match's results, DONE waits up to 5 seconds for the players whose games are still
  finding the new host. Before, the new host's DONE could end the match before a player had their results.
- **Redux HD.** When the host leaves a room, its new host's START waits until every player's game has found the new host.
  Before, a match started at once left the others out, told the connection was lost.
- **Redux HD.** A side whose players have all left the battle loses it at once. Before, the other side had to hunt down
  every unit left standing.
- **Redux HD.** When the host of a co-op room hosted from the menus leaves as the next mission's room opens, or just
  before it does, the room goes on with its campaign. Before, everyone was sent back to their games, or was left in a room
  that couldn't start. A room hosted from a launcher doesn't go on like this.
- **Redux HD.** A new co-op campaign whose host leaves after its first mission was lost keeps each player's 'Mechs and
  purchases under the next host. Before, a player who joined then had everything dealt out again.
- **Redux HD.** A co-op player's copy of the campaign that is further on than the next host's is backed up before the
  host's takes its place, and one that is there but can't be opened is never written over.
- **Redux HD.** After a won co-op mission with fewer MechWarriors for hire than players without one, the campaign's next
  are for hire early, at their usual price: in Prometheus the third player can hire one for the second mission. Before, they
  had vehicles alone until the fifth.
- **Redux HD.** A co-op script that takes strikes away does so on every player's game after the strikes called before it.
- **Redux HD.** A weapon a co-op host drags off a 'Mech in MODERN's 'MECH BAY goes where it's let go, even if the campaign
  is saved meanwhile. Before, nothing happened.
- **Redux HD.** In CLASSIC's PURCHASING and 'MECH BAY, what a co-op guest picks up stays in hand even if another player's
  change came in just before. Before, it could be let go at once.
- **Redux HD.** Co-op has TRADE, right of the 'MECH BAY: give the other players 'Mechs, vehicles, MechWarriors, parts and RP,
  or offer them for theirs. What's in the force or needed by the mission stays. A gift is theirs at once; an offer waits for
  their ACCEPT, and goes if what's in it does. TRADE shows when every player's game has it.
- **Redux HD.** In CLASSIC's TRADE, INVENTORY INFORMATION labels what you point at as what it is, whichever tab is open.
  Before, a 'Mech on the table or in the other player's list had a MechWarrior's labels with the MechWarriors' tab open.
- **Redux HD.** In TRADE, ComStar lends co-op's players RP at 15% interest a mission won, and leases each a Mad Cat for
  15,000 RP a mission. Both are taken from the player's RP after the mission, and what the RP don't cover is added to what
  they owe. RETURN ends the lease; with the Mad Cat sold or traded, its price, 92,790 RP, is added to what they owe.

### Graphics and Text

- Drawing shapes wider than the screen, empty images, lines that round outside the view, or damaged image data no
  longer hangs or overruns memory.
- The right edge of some sprites no longer draws one pixel onto the next row.
- Laser beams without a target position are no longer drawn from a random point.
- Long mission briefing text, help text and rank names no longer run past their buffers.
- Chat from an unknown player takes the first player's colour instead of crashing.
- A mech icon part for a location without armor no longer divides by zero when it picks its colour. It shows red, as
  in the original.
- The health bar over popup turrets and gates is green, yellow and red again instead of black.
- The health bar of a mech without weapons shows its health. The original divided zero by zero for it.
- A Light Transport is named as one in battle (Lt. Transport), as the store names it (OB-309). The original called it
  an Armored Car on the info page, its tag and the results, though it carries no weapons.
- A MechWarrior's rank on the DATA page no longer covers the end of a long callsign (OB-322). The original wrote it over
  the last letter of FIRESTORM.
- Buildings, trees, mechs and vehicles scrolled into view from any edge are drawn from the first frame any of them
  reaches the screen, instead of appearing once much of them is already on it (OB-192). The original measured an
  object it hadn't drawn yet as a small box at its foot, and drew a stretch of map's trees and buildings only once a
  corner of that stretch was on the screen.
- A Natural Gas Tower that a mission never turns on is drawn whole and unlit, instead of with the ground showing through
  it (OB-326). The original drew only the part of it that never moves.
- A mech facing the camera with its torso or arms turned to one side, as when it aims, draws its near arm in front of
  its torso and its far arm behind it, as at any other facing (OB-284). The original took a turn carried past half a
  circle as the other side's, so a Mad Cat aiming to one side had its far arm's gun drawn over its near missile pod.
- A mech falling or rolling over on the ground draws the arm that is up over its body and the one under it behind
  (OB-330). The original drew the same arm last as any mech rolled over, whichever side was up, so an arm under the body
  showed on top of it, and the arm that was up showed a bare shoulder.
- A mech limping to the screen's left keeps its legs, body and arms in step and together (OB-299). The original drew its
  left side by mirroring some of the right's parts, half a stride off as in a walk, but a limp's two halves aren't alike:
  a Nova Cat's, Fire Falcon's or Hunchback's arm floated clear of its body, and a Shadow Cat's, Bushwacker's, Awesome's,
  Hollander II's or Thor's body leaned away from its own legs. The parts that aren't mirrored now go where the mirrored
  ones have the body.
- A Centurion facing the screen's left is drawn once (OB-301). Its arms have its body drawn in them, and the original
  drew its mirrored body behind them too: a second helmet showed beside its own, most of all as it limped.
- A unit in an open gate is drawn over the gate's floor, in front of its far post and behind its near one (OB-312). In
  the original it went under the floor and both posts in the half of the opening farther up the screen.
- **Redux HD.** A mech limping, starting or stopping as it faces straight up or down the screen no longer loses part of a
  leg: the HD pictures between those facings, made of two different steps, aren't drawn.
- A mech lowering its guns as it walks or runs to the screen's left keeps its stride (OB-300). The original set its body
  and arms to the wrong half of the stride: a Centurion's legs jumped, and a Hunchback's, Hollander II's or Thor's body
  and one arm stayed out of step with its legs.
- **Redux HD.** A tree a mech knocks over no longer vanishes for a moment as it starts to fall. The expansion's trees
  fall and crumble from an empty first frame, which the original's frame lock (15 a second) steps past; the fall now
  starts as it does there at any frame rate.
- **Redux HD.** In multiplayer, a guest's screen no longer freezes a mech mid-stride for three seconds when it reaches
  the end of its move. A mech made to wait for a unit in its way keeps its
  stride on a guest's screen too, even in its move's last few steps, and a guest's mechs no longer stop for a moment
  at a way point or a turn in a long move where the host's walk on (OB-189): the host says in its moves' messages
  whether a move ends there, and sends a mech's next steps as soon as they're planned. With an older host, guests see
  these as before.
- **Redux HD.** In multiplayer, the host tells the other players' games of a unit's order (a move, a stop, a jump) as
  soon as the unit has its way planned, not at its next regular update up to a fifth of a second later: a guest's units
  answer a little sooner (typically by 0.07 seconds, the slowest by 0.12), whatever the connection.
- **Redux HD.** In multiplayer, the host tells the other players' games of shots, hits and critical hits as they happen,
  not at its next regular update up to a third of a second later: a guest sees shots sooner (typically by 0.15 seconds,
  the slowest by 0.21), whatever the connection, and their damage within a tenth of a second of their landing. A guest
  whose connection has fallen behind gets them as before, and so do co-op's guests for a third of a second in every
  four, just after the host's check that the games are alike.
- **Redux HD.** In a match, a pilot who ejects comes to the same end in every player's results, however close the last hit
  on the cockpit, and with the 'Mech's ammunition blown up too. A hit made just after a pilot ejected often reached
  the other players' games before the ejection and cost the pilot one more wound, so the results there listed a pilot as
  killed who had lived. With a game of 0.9.4 or earlier in the match, it can still happen, but rarely.
- **Redux HD.** Ammunition blowing up on another player's game blows up only the rounds left: in co-op, one the 'Mech had
  just fired could blow up there too, and do more damage than on the host's.
- **Redux HD.** Rain and snow over a forest no longer slow the game to a crawl. With rain or snow picked in HD OPTIONS or
  for a match, a forest your units had uncovered took a mission from 120 frames a second to as low as 40 on a fast Mac,
  and a thick one to a frame every two seconds.
- **Redux HD.** The HD ground on the expansion's maps (and the maps made in its colours) is the expansion's lifeless
  grey-tan, as in the original, not violet with blue specks or the original campaign's green: its HD art was coloured
  from the original campaign's palette, which the expansion's recolours.
- **Redux HD.** Sensor contacts' blips spin at the same pace at any frame rate, showing every frame of their art, and
  ping once each time round. A turret's, train car's or elemental's spun and pinged four times as fast at 60 frames a
  second, and the others' skipped frames or slowed with the frame rate.
- The game no longer jumps a quarter of a second ahead every few minutes (on a Mac every 3 minutes, on Windows every
  7). The original split the computer's clock count in two halves to time a frame, and a frame during which the count
  carried into the upper half came out far longer than it was, so the battle moved on by the most a frame may, a
  quarter of a second, at once (OB-062).
- Text shows ´ ¨ ° ¿ « » § ² º and ½, which the game's fonts listed but left blank: the marks are cut from the fonts'
  own é, ë and å, ¿ « » are made from ? < >, and the rest are drawn in the fonts' style.

### Mission Editor Fixes

- Loading the fade tables from `misc.fst` no longer overruns memory on every start.
- Loading a mission no longer crashes on an objective that doesn't load, an objective with more than three script
  rows, a unit or structure link whose object isn't on the map, an order that names a missing structure, or a mission
  without a save file. A unit whose orders don't read keeps its default orders.
- Changing an objective's value no longer leaves it pointing at freed memory.
- Saving no longer crashes on a guard or destroy order without a structure, a kill or escort order without a unit, an
  objective whose structure or unit is gone, or a Move to Area objective whose flag was erased.
- Saving makes `Data\Savegame` and the mission folders when they're missing, where the original quit without a word. It
  no longer quits when a file for a distribution file can't be opened, nor writes to a path map or tactical map file that
  didn't open.
- The multiplayer save no longer overruns memory with a long description.
- Opening a match map no longer loses the teams' resource points when its save's checksum or offsets have a certain byte
  (1A), or its name has `FITend` in it, which the next save then wrote for good.
- Reading a damaged Access database no longer reads past its pages, and a column name holding a bracket no longer
  breaks the import.
- Pressing a tool's key while dragging on the map no longer leaves the view using a deleted tool.
- Changing a control structure's side no longer crashes when one of its linked buildings was erased.
- A gate, sensor tower or turret control that was turned or damaged can be linked to its controller again without
  stopping every later save of the map. It was linked twice, which the mission database refuses.
- Closing the editor after changing only a unit's settings (its orders, pilot, paint scheme, side or variant) or a
  building's side now asks to save them. The original closed without asking and lost them.
- Closing the editor while a tool is in use asks to save what the tool did.
- Closing the editor after a save that was refused (a match map without its drop zones, say) or that failed now asks to
  save, and the changes can still be undone. The original took the map for saved, and closing lost the work. So does
  closing after **Save Map Only**, which doesn't save the mission's units, objectives or settings, or after showing the
  cells.
- A save that can't write one of its files says which one and fails: a read-only file, or one another program has open,
  before any file is changed; a full disk, as it's met. The original showed an empty box, stopped without a word or
  counted as saved, by the file. A solo mission's `.sol` is written beside the old one, which it replaces once it's
  whole, and an empty or missing `issolo.pur` or `clansolo.pur` stops the save instead of leaving the player's
  inventory out of it.
- **File > Open** asks to save the open mission's changes first, and a map opened with **Load Map Only** asks for a name
  when it's saved. The original dropped the changes without asking, and saved the map over the mission that was open
  before.
- A new map saved under another map's name on closing (or on **File > Open**) no longer deletes that map when the save
  is refused or fails, and a map takes a new name only once it's saved under it. The original deleted the other map's
  `.fit`, so it couldn't be opened again.
- Drawing or saving after the libraries failed to load no longer uses the freed map.
- The Select Mission dialog no longer crashes on a preview picture that isn't 256 colours.
- Mission names with accented characters no longer read outside the character tables.
- A damaged tile, shape, packet, archive, FIT entry or order in the data no longer crashes the editor or reads past its buffers.
- Objects near the map's edges no longer write outside the map, the tactical map picture or the mission marks
  picture, and objects near the top and left edges are no longer drawn or hidden at random.
- The editor reads a palette of the game's (`hb.pal` or `ghb.pal`) that lies loose in its palette folder. The original
  looked for it under a path with the game folder written twice, and then opened no map.
- When a map can't be opened because one of the game's files is missing, the editor waits for you to open another. The
  original had closed the one before by then, and crashed when the mouse next moved over it. The **Problems** pane no longer
  lists that one's.
- Long words in the editor's tables, `System.cfg` and the dispatch text, and a dispatch file shorter than 256 bytes,
  no longer overrun memory.
- The pathfinding maps no longer overrun memory on maps with more than 5000 doors or very long routes.
- A saved map no longer marks a place as out of reach when the way there crosses exactly 256 areas, or a multiple of
  256. A unit working its way off blocked ground looks for a spot that leads to its goal, and passed over those
  (OB-285). No map in the game or among the fan maps has a route that long, so every one plays as before.
- Packing very small or very large packets into save and distribution files no longer overruns memory.
- A side with more than four objectives no longer overruns the objectives dialog.
- Closing the editor's window while a mission's briefing is open from its settings no longer crashes.
- **Paved Road** can be picked in the Force list. It was past the end of the list the original opened.
- An order on a building that shares its tile with a mine reaches that building. The original could number it one too high.
- 47 objects of the shipped maps that the editor's list left out (tree variants, homes, silos, repair bays, runway lights,
  older mines) show and can be placed. The original dropped them from any map it opened and saved.
- A map can hold the objects of both terrain sets, Port Arthur's and Cermak's, as many fan maps do. The other set's come
  after the map's own in the Buildings list. The original dropped them from any map it opened and saved.
- An object whose spot another's outline covers, as a turret beside a turned gate control, shows, can be picked, and
  stays in the map. The original gave a click on it to the other, and dropped it from any map it opened.
- Moving an objective's area, or deleting the objective, no longer moves or deletes a building at the area's centre. The
  original took whatever stood there for the area's flag.
- A turret control that is moved stays linked to its power station.
- A side chosen in a building's menu can be undone.
- **Redux HD.** A power station can be linked to sensor controls, and to turrets and sensor towers by themselves: those stop
  when it is destroyed, and their control goes on. The two plants that stand still, "Main Power (Off)" and "Auxiliary Power
  (Off)", can be linked too.
- **Redux HD.** A building's menu links it: **Link to a Control or Power Station** on what is controlled, **Link Buildings
  to This** on what controls, and **Remove Links**. With the Link tool the first click can be on a turret, a gate or a
  sensor tower too.
- **Redux HD.** A unit's orders can say how far it follows an enemy (**Chase**), and how much an enemy must be worth before
  it attacks it (**Least Enemy Value**), so a strong unit doesn't stop for a small vehicle.
- **Redux HD.** A building can have a name of the map maker's own for the player who points at it, and show one of its type's
  animations from the start: a power plant at work, a marker's lights (**Building Settings**, by a double click or in its
  menu). A copy of a finished map keeps those its script gives.
- **Redux HD.** A drop zone can say which way its four units face and which way their square goes from it (**Drop Zone
  Settings**, by a double click or in its menu), and the map shows where they stand. A copy of a finished map keeps its own.
- A click that only selects a building or unit leaves it where it is; it moves once it's dragged. The original put its
  middle on the spot clicked, and kept a step to undo for it.
- A drag that begins on empty ground no longer picks up and moves the first building or unit it crosses.
- **Edit > Select All** (Ctrl+A) selects the whole map with its buildings, units and Drop Zones. The original's command
  had no menu line or key, and left the units out.
- Changing a unit's side takes away the objectives and the other units' orders that name it only with OK, once you said Yes
  to each. The original took them as you answered, even if the settings were then cancelled, and only the first objective of
  several.
- Clicking the side a unit is on already, in its settings, does nothing. The original asked to reset the orders that name a
  unit, and on Yes did.
- Redo waits while a unit's settings are open, as Undo does. Redoing the unit's removal then crashed the editor. Both
  wait while the objectives are open too, and while a target or path is picked on the map.
- Answering No to a question Undo or Redo asks leaves the map as it was and keeps that step, to undo or redo it later. The
  original took some of the step's objects away and went on past it.
- Undoing an erase brings back everything that went with it: a control's links, the objectives, and the orders of units that
  aimed at it. So does undoing water, a cliff or a change of height that took a building away. The original brought back the
  building alone, or after water on level ground, nothing.
- Erasing a selection asks its questions first, and a No keeps all of it. A No to losing what stands where the height
  changes leaves the ground as it was. The original changed it all the same, and could leave the unit in the water.
- Undoing hills, cliffs, water, concrete, crops or a change of height brings back the ground there was before the drag. The
  original left some of it as the drag had painted it, such as grass where there was concrete or dirt.
- **Set Height** on the whole map, applied more than once, is undone to the ground there was before the first.
- **Set Height** on the whole map and **Make Hilly** take off what they put in the water, and ask first if an objective or an
  order names it, as every other change of height does. The original left units and buildings under water.
- **Apply** in **Set Height** changes nothing when no number is typed. The original said so, then set the ground to the last
  height it had taken.
- A change of height leaves a bridge and concrete alone where the ground stays as high as it was. The original took a bridge
  off the water there, and Undo didn't bring it back.
- Concrete and crops lowered to height 0 become water. The original left them there, and the units on them.
- Undoing a turn no longer undoes the building's links, nor asks about its objectives. A unit turned more than once in a
  drag turns back all the way.
- **Erase**, **Rotate**, **Damage** and **Repair** work on the object you clicked on a map just opened, and after you let
  go of a building in Map Features. The original took the tool there and let the selection go.
- A fast stroke with **Erase** or **Repair** takes all that the pointer went over, also after you used **Select**.
- A click with **Link Buildings** or **Unlink Buildings** that moves a little on a building is one click. In the original it
  let the control building go again, or took off a turret's second link too.
- **Repair** with an intact building selected too: **Redo** no longer destroys that one. **Rotate** with a drop zone
  selected too no longer changes the order of the drop zones.
- Double-clicking a unit while a target or path is picked on the map no longer crashes the editor when the pick ends.
- Backspace takes off a path's last point also while a unit is selected. It erased the unit, and OK in the unit's settings
  then crashed the editor. The other commands no longer change what's selected during a pick on the map either.
- A right click does nothing while you pick something on the map, and a unit can't be rotated from its menu while its
  settings are open: they could be left with a unit that was gone.
- Taking another tool while you pick a path takes the path's lines off the map.
- What opens another box, and what opens, saves or closes the map (**File**, **Mission**, **Find** and **Set Height**), waits
  while you pick something on the map. A map opened, or **Mission > Objectives**, closed the box that waited for the pick,
  what you had changed in it was lost, and a save went without it.
- What was selected before a pick on the map is selected again after it. The pick left nothing selected.
- A save no longer waits for the map's Redux HD briefing map and minimap: they are drawn while you go on, several times
  faster, and left as they are when nothing they show has changed.
- The editor's messages stay in front of its window. A click on the map could put one behind it, and the autosave waited for
  its OK.
- Linking a turret, gate or turret control can be undone, one link at a time, and undoing it gives back its side. The
  original kept no undo step for it, so Undo took all of the control's links at once. Unlinking a turret and its control in
  one drag can be undone too, and a turret clicked after Undo took back the click on its control is still linked to it.
- Redoing the unlinking of a turret control no longer takes its power station's links instead, and undoing a power station's
  no longer changes its turret controls' side.
- A turret control linked to another power station leaves the first. In the original both could keep it.
- Team 2 wins by its own number of objectives. The original counted team 1's for it, so a match whose teams had different
  numbers could end too soon or never. The game's own maps play as they did.
- A 240-tile map gets a movement map of its own size. The original gave it a 180-tile map's.
- The **Tactic** list says what a unit does. The original's names were those of other tactics, all but **Default** and
  **Fire from Long**: "Attack Rear" made it jump now and then, and "Stop to Fire" kept it at medium range. Finished maps
  play as they did.
- An escort keeps to the side of its unit you choose. The original's **Direction** put it ahead, whichever you chose.
- Objectives: "After Last Action" works for every kind, those about units can be used in a match, holding a building works,
  a time limit and resource points of an objective's own are saved, and a second action about the allies looks at the
  allies. The original's did nothing, or stopped the mission's script.
- A side's first objective waits for none, though "After Last Action" is on, as once the objectives before it are removed.
  The original's waited for one that wasn't there, or team 2's for team 1's last.
- "Allow enemies" on an area to reach says what it does. It said the opposite.
- A mission with a building to salvage can be saved.
- A copy of one of the game's maps lets units move where the game's own does. Saving it closed ground that the original
  leaves open.
- A distribution file no longer holds the name of a folder on your computer.
- A solo mission in a `.dpk` with another name than the mission's can be played. The game looked for a file the `.dpk`
  had by its own name.
- The status bar says what the objectives' and settings' menu lines do. It showed words of other boxes for seven of them.
- While you pick something on the map for a box, the status bar says what to click and how to go back. Esc then brings the
  box back as it was. The original emptied the field, and before a path's first point the unit's settings didn't come back.
- Tab goes through every row of the objectives, and gets to the buttons that pick a target. It went round in one row, past
  the buttons.
- Without the HD art, small units and buildings keep their proportions in the lists. Their pictures were stretched, and a
  windmill's had no sails.
- Saving no longer empties the undo list: what you did before a save can still be undone.
- Opening a side's objectives, or cancelling its settings, no longer marks the mission as changed.
- Pressing OK again after one of the objectives was refused no longer adds a new objective twice, or reads one that was
  removed. Cancel then leaves all of them as they were, and OK with nothing changed doesn't mark the mission as changed.
- Two objectives of a solo mission that name the same unit each count all of their units. The original left it out of the
  first, which was then won with the unit alive. Saving such a mission again cures it.
- Esc and Enter work wherever you are in the objectives and in a unit's settings. In a row's boxes or among the orders'
  values, they did nothing.
- The player briefing and a unit's settings fit a small screen at Windows' 150% scale. OK and Cancel were off its foot.
- Two objects on one spot, mostly trees, which the editor shows as one, both stay in the map when it's saved.
- **Redux HD.** The tactical map's outline is where the map is when a match map is opened after a single-player mission, or
  the other way round. It stayed where the one before had it until you scrolled.
- Thinning a forest no longer reads freed memory, and a dock's overlay no longer comes from leftover memory.
- Every template texture is looked up when the cell map is built. In the original, the first texture missing from
  `Template.txt` broke every later lookup, so every template texture after it blocked all its cells. The cell maps now
  match the ones shipped with the game, and building twice in one session gives the same result.
- Saved files no longer carry stray memory: a map's `.fit` ends at `FITend`, the campaign file, `.sol` and `.mpk` end
  with their text, and the unused parts of the `.gmm` path map are zeros.
- The drop zone and objective marks are drawn on the logistics map picture. On Windows NT and later the original drew
  garbage pixels instead.
- More than six objectives no longer draw garbage marks, and marks near the picture's edges are clipped.
- A `.dpk` is written under the whole name you choose. The editor took each `.dpk` out of the name first: `YARD.DPK`
  became `YARD.DPK.DPK`, and `yard.dpk.v2.dpk` replaced `yard.v2.dpk` without asking.
- **Redux HD.** On a disk that is nearly full, a `.dpk` is no longer written without the map's Redux HD pictures. The editor
  says that it can't be written.
- **Redux HD.** In **Map Features** of the map editor, a match that you pick no longer moves the list back to its top.
- **Redux HD.** The map editor's messages about one of the game's own maps, and the notes on what a copy of it will not
  have, are in short, plain sentences. Many notes about one kind of thing are one note.
- Writing a `.dpk` of a map called Terrain, Mission, Art, Shapes or Misc no longer deletes the game's archive of that name
  (`TERRAIN.FST`). The original made its own under the map's name in the game's folder, and deleted it when it was done.
- Deleting or saving a map no longer takes another mission's briefing. The original names a match map's briefings by a
  letter before its name, so deleting `ross` deleted `cross.txt`, the briefing of `cross`. The editor asks for another name
  when a save would write over one.
- A mission saved over one of the other kind, a match map over a single-player one or the other way round, takes the old
  one's place in the game too. The original left the old one's start, which the game went on listing.
- A map whose save was stopped halfway says that some of its buildings are missing as it opens. It opened without a word,
  and the next save lost them for good.
- A new map of 240 tiles has hills and water all over. Its lower part had none.
- A map can be called Working. The editor wrote its own files over it.
- A save that fails partway leaves the map and its mission as they were. It left some of it new and some old. One that is
  cut short, as by a crash or a power cut, is put back when the editor or the map command next starts. A full disk is said
  too: a mission script or a `.dpk` cut short passed for a whole one.
- A save that can't work out where units can move, as `Teditor\template.fit` is missing, fails. It wrote a map with nothing
  in the way.
- Cancelling a save no longer clears the orders of a unit whose wall is gone.
- Deleting a map says which file couldn't be deleted, and the map stays, whole. It went from the list, and the game could
  still show it.
- **File > Open Recent** opens one of the last four maps. The original kept the list, and no menu showed it.
- **Redux HD.** A damaged unit with **Goes for repairs at (%)** goes to a repair bay that is more than about 25 cells
  away. Before, it stayed where it was. To get this in a map that you made before, save the map again.
- **Redux HD.** In **Open Recent** on Windows, the maps of another copy of the game are grey. The map of the same name in
  this copy would open in its place.
- Closing the window while you pick a place, a unit or a building for a unit's settings or the objectives brings that box
  back, with what you changed in it. The editor closed, and the changes were lost.
- When you say No to a unit's change of side, its orders go on taking the targets of the side it stays on.
- The Delete key in the Save box deletes the map picked in the list. The original deleted the one whose name was typed below
  the list, whichever was picked.
- A `.dpk` that can't be written whole leaves the one that was there as it was, and none is made without its units'
  orders. The one before was gone, and a `.dpk` that lacked a file passed for a good one.
- A quotation mark in an objective's name no longer cuts the name short in the game, which shows it as '.
- Undo takes back all that OK in a unit's settings changed, in one step: its side, orders, variant and the rest. With its
  side, the objectives and the other units' orders that went with it come back.
- A map opened after one with the other set of tiles no longer shows in that one's colours (green water).
- Units find their way over a map by its roads, bridges and walls. The original planned a saved map's long routes as if
  it were all open ground.
- **Redux HD.** In the dark theme, a greyed line of an objective's **More** reads clearly, and the map's scroll bars stay
  dark when a match map is opened after a single-player mission.
- Fixed several memory, file and handle leaks.

---

## Known Issues

These bugs are in the original MechCommander Gold. Some of these bugs are kept on purpose due to either preservation of original gameplay or due to uncertainty of the effect the change will have. Some of these Known Issues will be fixed at a later time.

### Turrets

- **Turrets snap onto their target instead of turning toward it.** Every turret has a turn rate in its data (45 or 360
  degrees per second), but a mistake in the original code makes the turret face its target at once. Fixing the turn
  alone would look worse: turrets don't wait to face their target before firing, so a turning turret would shoot out of
  its side or back for up to 4 seconds. A proper fix would also need turrets to hold fire until they face the target,
  which makes them weaker than in the original game.
- Turrets never show their damage effect. Two turret types have one in their data, but the original drops it.
- Every turret's weapons are always switched on. Turrets have a flag that switches their weapons on and off, but we
  haven't yet found where the original sets it, so Redux turns it on for every turret. Turrets fire as they do in the
  original, but if the original could switch a turret's weapons off (from a mission script, for example), Redux can't.

### Units and Combat

- Idle elementals drift toward the top-left of the map instead of wandering at random.
- Elementals that can't jump are removed when the camera scrolls away from them. This may be intended.
- Playing as the Clans, a destroyed friendly elemental counts as an enemy kill for the voice-over.
- An elemental pivoting to reverse keeps its old throttle.
- Units can be filed under the wrong terrain block.
- A player order given during an alarm is treated as an alarm response.
- Laser beams are widened in the wrong direction and can look twisted or collapse, never show their hot core colour,
  and friendly projectile lasers show enemy colours except at the tip.
- Buildings with no team belong to the player's team.
- A light wall with no damage level in its data falls to any hit.
- Capturing a prison with a seated vehicle loses every prisoner but one.
- Train cars collide with every wall, bridge and forest in their terrain block, their sounds stutter, and lightly
  damaged cars derail more often than heavily damaged ones. A train car's health bar and `getunitstatus` grow as it
  takes damage.
- Arm sprites stay mirrored once they have faced left.
- Mech leg animations drift when the frame rate drops below the animation's.
- A hit that would kill a pilot always does, though the game rolls for an escape: a pilot who gets out has one wound left,
  and the ejection costs one (OB-288). Kept on purpose, like an ejection ordered on the last wound: the last health bar is
  a last stand. Redux HD 0.8.6 to 0.9.6 let such a pilot live.
- Removing a salvageable object twice drops another from the salvage list, and the 101st hides the 100th.
- Each closed pilot status window leaks a little memory.

### AI and Pathfinding

- Long-range pathfinding can expand doors out of order and choose a costlier route.
- Diagonal steps are blocked or allowed by the mines of an unrelated tile near the map's top-left corner.
- Cells reached a second time during a search look more expensive than they are.
- Paths go through Clan mechs standing on bridges, but not Inner Sphere ones.
- Withdraw and scatter points picked near an impassable spot can be inside the blocked cell.

### Logistics and Menus

- **A damaged engine can be removed from a mech by an item repair.**
- Moving two mechs, vehicles or pilots in a row between lists can corrupt both lists.
- A lance holding only vehicles can show 0 tons.
- Pilots of the same rank are listed in a scrambled order in the mission results.
- Non-weapon equipment shows a range of "0.0 m".
- A multiplayer save always uses the default pilot costs.
- Small memory leaks when a multiplayer session ends.

### Interface

- The Ctrl+Alt+G cheat (gates stay closed) also destroys the player's targets.
- About every 7 minutes one frame runs as a long 0.25-second step.
- Dragging the resize handle of a title-less window resizes the screen instead.

### Sound Issues

- **Every sound effect plays centred: stereo panning has no effect.**
- Inserting a radio message ahead of 7 queued ones drops the lowest one even though there is room.

### Multiplayer Issues

- Clients see turrets' missed shots land near the centre of the map.
- Units warp on clients more often on high ground.
- Some move messages reach the clients as garbage.
- Terrain fires of 64 seconds or more go out early on the clients.
- A client's orders only sort the units into formation when group 3 is part of the order.
- Turrets aiming at buildings aim at a random unit, or at nothing, on the clients.

### Mission Scripts (Modding)

These only matter when writing or editing mission scripts (ABL).

- Every string comparison is true.
- Numbers with an exponent (`1.5e3`) are a syntax error.
- `stopmusic` can't be compiled.
- `playwavefile` runs its second argument as the next statement.
- `orderwithdraw` leaves an extra value on the script stack.
- `setcaptureable` on a turret overwrites its last fire time, and `wasevercapturable` is true for any turret that has
  fired.
- `getmaxarmor`, `getobjectdmgpts`, `setcurrentbrvalue` and the guard, scan and mode routines compile but fail with
  "Undefined ABL RoutineKey", and `getobjectmaxdmg` returns the damage taken.
- `addprisoner` puts the prisoner in every empty slot of the prison, not just the first.
- A camera block without `MinScrollSpeed` gets a `DistanceThreshold` of 90.
- `getrepairstate` returns -2147483648 for a part that isn't a unit, or a unit with every location destroyed, so it
  passes any "below n%" test.

### Mission Editor Issues

These are in the original Mission Editor.

- **Saving a mission with a prison stops with "Object required", and one with a structure that has salvage stops with
  "Type mismatch".** So does a Guard Structure objective whose third parameter is "Yes".
- Some objective actions and structures write `.ABL` files that don't compile: an action given a parameter it doesn't
  know, a captureable Power Control, and a lookout point that uses neither a radius nor ABL.
- Allied move objectives wait for the player's force or lance instead of the allied one.
- In multiplayer scripts a Perimeter Alarm raises the general alarm twice, and its name is used as typed, so spaces or
  punctuation in it break the script.
- A secondary objective's success repeats its status line in the `.ABL`.
- The saved map's highest and lowest points are swapped.
- Every multiplayer save says the map is on Garotte, Port Arthur maps too.
- Deleting a mission in the save dialog leaves it in the database, so it comes back in the list.
- A map saved without mission data opens from the recent files list as the mission of the same name, or not at all.
- Linking a structure that wasn't linked, taking rough off with the alternate button, and objects erased with an
  overlay tool's alternate use can't be undone.
- The right-click menu opens away from the cursor, by the view's distance from the screen's corner.
- Double-clicking beside a unit opens its settings only when the unit is in the column to the right.
- Ctrl+Shift+Tab turns the Map Features palette forward, not back.
- The lower tool's alternate use is never allowed.
- The goto, circle and patrol orders show the wrong description in the order dialog.
- Transition tiles never pick their first variant when they have others.
- Colours 233 to 245 ignore the gamma setting, and the brightest colours brighten to dark ones.
- The hourglass cursor stays after a failed save.
- The error message for a mission file missing while writing a distribution file is empty.

### HD Lighting

- **Redux HD.** The sun doesn't shade mechs, vehicles, buildings or objects: their HD art has no lighting data yet.
