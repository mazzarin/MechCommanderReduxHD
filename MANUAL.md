# MechCommander Redux HD: the Manual

How to install and run Redux HD, what its options do, and how a launcher sets up a match. The [README](README.md) has
the short version, and [EDITOR.md](EDITOR.md) is the map editor's guide.

- [The HD Options](#the-hd-options)
- [Running the Game](#running-the-game): [Installing](#installing), [Keys](#keys), [Playing with
  Others](#playing-with-others), [Command-Line Options](#command-line-options),
  [Premade Matches](#premade-matches), [Saves and Settings](#saves-and-settings)
- [Reports](#reports)
- [Mission Editor](#mission-editor)

## The HD Options

Each is a setting in Preferences, on until you turn it off. ORIGINAL, in Preferences' HD section, puts the original's
look back.

- **HD art.** The units, buildings, trees, ground, effects, menus, briefing maps and movies, drawn again larger from the
  original's own pictures and checked against them. HD ART SIZE picks a smaller set for computers with less memory.
- **Light.** Shots, fires and explosions light the ground around them. Dusk darkens a mission, and night darkens it
  further, the mechs' and vehicles' headlights on. Shadows darken the ground instead of covering it in black, the sun
  shows the ground's bumps and slopes, clouds' shadows drift over the battlefield, and forests sway in the wind.
- **Weather.** Rain, downpours with thunder and lightning, light snow, snow and blizzards. Puddles gather and feet
  splash in them, the rain catches the lights at dusk and night, and the snow settles as the mission goes on. A mission
  has the weather its map maker set, or every mission has the weather you choose.
- **Motion.** Walking mechs and the scrolling view move smoothly instead of a whole pixel at a time, and mechs turn
  smoothly.
- **Orders.** BETTER PATHFINDING (it changes play) has a group you send running take the shortest way there, its faster
  units going round the slower ones or by another street instead of stopping behind them. In a match it's the host's
  choice, under MATCH OPTIONS.
- **Effects.** Flecks, debris, smoke, embers, splashes and wakes. The biggest blasts shake the screen. Mechs leave
  footprints where they step, and more prints and craters stay.
- **Sound.** The music, effects and voices, cleaner, the voices heard over the battle; rain and thunder.

## Running the Game

### Installing

The Windows installer is signed. The Mac's isn't yet (by an Apple developer account), so macOS stops it the first time.
Nothing is wrong with it: macOS stops any program that isn't signed.

**On a Mac**, the [download](README.md#download)'s `.pkg`:

1. Double-click the `.pkg`. macOS stops it: *"MechCommander-Redux-....pkg" Not Opened*. Click **Done**. Don't click
   **Move to Trash**, and don't press Return: that deletes the installer.
2. Open **System Settings**, click **Privacy & Security**, scroll down to **Security**, and click **Open Anyway** next
   to the installer. Click **Open Anyway** again, and type your Mac's password if it asks.
3. In the installer, click **Continue**, then **Agree**. Leave **Redux HD art, sound and movies** ticked for the HD
   pack, or untick it. Click **Install** and type your Mac's password. It puts the **MechCommander Redux HD** folder in
   Applications.
4. Open Applications, then **MechCommander Redux HD**, and double-click **MechCommander Redux HD**. The first time, a
   small window shows the game's files downloading, then the main menu opens.

**On Windows**, the download's `-setup.exe`:

1. If your browser says the file isn't commonly downloaded, keep it (in Edge: **...**, **Keep**, then **Show more**,
   **Keep anyway**).
2. Run it. If you still see *Windows protected your PC*, click **More info**, then **Run anyway**.
3. Choose **Download it**, or **Use my copy of MechCommander Gold** and its folder (the one containing `SYSTEM.CFG`).
   Leave **Redux HD art, sound and movies** ticked for the HD pack, or untick it. Click **Next**, then **Install**; the
   setup downloads the game's files before it finishes.

Or [build it](BUILDING.md), then either put `MCRedux.exe` and `SDL3.dll` in your MechCommander Gold folder, or run it from
anywhere with `--data` (see below). A build you make yourself reads the game's files only; it never changes them.

The HD pack is a folder named `HD` in the game folder. One in your user folder (see [Saves and
Settings](#saves-and-settings)) is used instead, if there is one.

The game looks for its data in the first of these folders that contains `SYSTEM.CFG`:

1. The folder given with `-d` / `--data` (if it has no game, it shows an error listing every folder it tried)
2. The current folder
3. The folder `MCRedux.exe` is in (in a Linux build, the folder the AppImage is in)
4. The folder chosen or found last time
5. On a Mac, a copy of the game (`SYSTEM.CFG` beside `MCX.EXE`) beside the app, in `/Applications` or `~/Applications`
   (including inside a Wineskin, Porting Kit or Kegworks app) or in a CrossOver bottle
6. In a Linux build, a copy beside the program, the game it downloaded before, or a copy in `~/Games`, on the Windows
   drive of Wine (`~/.wine`, or `WINEPREFIX`), Lutris, Heroic, Bottles, CrossOver, winetricks, PlayOnLinux or Steam's
   Proton, or in a folder a game set up in Lutris uses

If it finds several copies, or none, it asks which folder to play and remembers the answer. To choose again, hold Option
(⌥) as the Mac app opens, or start a Linux build with `MCREDUX_CHOOSE_FOLDER=1` set. A copy in the first three places is
played without asking.

### Keys

The original's keys work as they did. Redux HD adds these:

| Key      | With LAPTOP | What it does                                                                               |
|----------|-------------|--------------------------------------------------------------------------------------------|
| F6       | Ctrl+S      | Quick save, in a single-player battle                                                      |
| F8       | Ctrl+L      | Quick load: back to the quick save                                                         |
| V        | V           | Shows how far the selected units' weapons reach: held, or a press on and a press off       |
| X        | X           | In co-op, marks the spot under the cursor for the other players                            |
| N        | N           | Turns the selected units' headlights off or on ([night](EDITOR.md#time-of-day))            |
| F7       | F7          | Switches the menus between CLASSIC, the original's look, and MODERN                        |

CONTROLS, in Preferences, lists every battle key and changes any of them. LAPTOP there sets keys every laptop has, with
no keypad or F-keys. On a Mac, Command works as Ctrl.

In Preferences, RANGE RINGS sets whether V is held or pressed, and JUMP RANGE shows how far a jump you're aiming can go.

### Playing with Others

- **Removing a player.** The host can remove a player who has walked away. In the room, right-click the player. On the
  planning screens, right-click their name in the bar, or in CLASSIC their light. Enter does the same with the keys on
  the player. The game asks first, and the player can't come back for 10 minutes.
- **Chat.** What's said in the room is still there in the planning and the battle, and back in the room. The battle's
  CHAT scrolls back with the mouse wheel over it, by dragging its lines, and with Page Up and Page Down while you type.

### Command-Line Options

```
MCRedux.exe [-d|--data <install folder>] [--user <save folder>] [game options]
```

| Option                     | Description                                                              |
|----------------------------|--------------------------------------------------------------------------|
| `-d`, `--data <folder>`    | Your MechCommander Gold installation (the folder containing `SYSTEM.CFG`) |
| `--user <folder>`          | Where saves, preferences and temporary files go                          |
| `-h`, `--help`             | Shows the list of options                                                |
| `--preview-map <name>`     | Opens the multiplayer map `<name>` (`.mpk`, without folder or extension) as the map editor's Preview does: one game with nobody playing, paused once it starts, the whole map shown with every unit, the camera free to scroll and zoom. RESUME lets the computer's units play; ABORT MISSION (or Enter while paused) quits, with no results. The game folder's copy of the map is read over the save folder's. |

The original game's own options are passed through unchanged:

| Option            | Description                                                         |
|-------------------|---------------------------------------------------------------------|
| `-mission <n>`    | Starts mission segment `n` directly, skipping the logistics screens |
| `-load <file>`    | Loads a saved game                                                  |

For example:

```
MCRedux.exe --data "C:\Games\MechCommander Gold"
```

### Premade Matches

A launcher (or a script) can set up a multiplayer match before anyone starts the game, so nobody has to pick the
mission, drag names onto teams or type resource points. Start the host with `-host` plus the match, and each other
player with `-join` and the `-player` name the host's `-slot` entries use:

```
MCRedux.exe -host 28800 -player Alice -session "Match42" -maxplayers 4 ^
  -matchmap desert_duel -team1rp 20000 -team2rp 15000 -team1tech is -team2tech clan ^
  -slot Alice 1 0 -slot Bob 1 1 -slot Carol 2 0 -slot Dave 2 1

MCRedux.exe -join 192.168.1.10:28800 -player Bob -session "Match42"
```

The players wait in the session screen. When every player named by a `-slot` has joined, the host checks that they are
exactly the roster and that every machine has the mission file, then takes everyone straight to the mech bay, with the
mission, points, tech bases and teams set. Guests need no extra options.

| Option (host only)                    | Description                                                                          |
|---------------------------------------|--------------------------------------------------------------------------------------|
| `-matchmap <name>`                    | The multiplayer mission (`.mpk`), without folder or extension. Every player needs the same file in the same place. |
| `-team1rp <n>`, `-team2rp <n>`        | Resource points for **each player** of the team (the session screen's figure is a team's pool, shared out among its players). Without them each team has the points the map's room shows. |
| `-team1tech <is\|clan\|all>`, `-team2tech <is\|clan\|all>` | The team's tech base; `all` sells both sides' 'Mechs and components, when every player's game has it. Without them the mission's are kept. |
| `-slot <player> <team> <slot>`        | Puts the player named `-player` on team 1 or 2, in slot 0 to 2 (the slot decides the player's drop zones). One per player, up to six. |
| `-matchweather <weather>`             | The match's weather: `clear`, `rain`, `downpour`, `lightsnow`, `snow` or `blizzard`. Without it (or with `mission`), the mission's own. It changes play as the [map editor's guide](EDITOR.md#weather) says. |
| `-matchtime <time>`                   | The time of day every player sees: `day`, `dusk` or `night`. Without it (or with `mission`), the mission's own. Units see as far as in a mission set then: at dusk 0.8 of the day's sight, at night 0.6 (or 0.5 with the [lights](EDITOR.md#time-of-day), when every player's game has them). |
| `-matchbraking <on\|off>`             | Taken for launchers that pass it, and changes nothing: no match brakes. |
| `-matchartillery <on\|off>`           | Off: commanders get no artillery strikes. On (the original's) without it. |
| `-matchprobes <on\|off>`              | Off: commanders get no sensor probes or camera drones. On without it. |
| `-matchsensors <on\|off>`             | Off: units find their foes by sight alone: no unit's or sensor tower's sensors (a commander's sensor probe still senses). On without it. |
| `-matchmines <on\|off>`               | Off: no mines: the map's minefields are cleared and mine layers lay none. On without it. |
| `-matchpathfinding <on\|off>`         | On: every player's running units find their way as a group, the faster ones going round the slower. Off: the original's. The host's PREFS setting (BETTER PATHFINDING) without it. |
| `-matchpilot <rank>`                  | The most skilled pilot for hire: `elite` (the original's, without it), `veteran`, `regular` or `green`. |
| `-matchlrms`, `-matchsrms`, `-matchthunderbolts`, `-matchppcs`, `-matchlasers`, `-matchpulselasers`, `-matchflamers`, `-matchautocannons`, `-matchgauss`, `-matchmachineguns`, `-matchlongtoms` `<on\|off>` | Off: no weapon of that family, Inner Sphere's or Clan's (SRMs with Streaks, autocannons with Ultras and LB-Xs, Gauss rifles with the Rail Gun, Long Toms with the Sniper): none sold, a mech comes without them (their tonnage free for others, its price that much less), a vehicle carrying one isn't sold, and every unit dropped loses any it still has. On without it. |

The players in the session must be exactly the ones named, and the host must be among them. If one is missing, an extra
player joined, the host lacks the `.mpk`, or a guest says it lacks it (or doesn't answer within 15 seconds), the host
stays in the session screen with a log message and can start by hand. A locked mission keeps its own points and tech
bases. The game checks only that each player has a file of the mission's name, not that it is the same file, so a
launcher should check the files match.

The host picks the same options in the game, under the room's **MATCH OPTIONS**, and a host started with them but no
`-matchmap` opens the room with them chosen. That room can play a co-op campaign too: it offers CHOOSE CAMPAIGN
(CAMPAIGN in CLASSIC) while three players or fewer are in it. Each option is played only if every player's game has it:
every build says what it has when the session screen opens (and when asked for a mission file), the host passes on what
each said, and while a player's game lacks an option, the match plays the mission's own (artillery, probes, sensors,
mines, elite pilots and every weapon on, units finding their way as in the original) and every player's MATCH OPTIONS
names the players whose games lack it. A game that says nothing, as the original's, lacks them all. A player with
WEATHER or HD LIGHTING off still sees the original's clear day.

### Saves and Settings

Without `--user`, saves and preferences go to your user profile, never to the game folder:
`%APPDATA%\MechCommander Redux\` on Windows, `~/Library/Application Support/MechCommander Redux/` on a Mac, and
`~/.local/share/MechCommander Redux/` on Linux (in `XDG_DATA_HOME` when it's set). Saves already in the game folder
still show up in LOAD GAME. Saving over one writes your profile's copy and leaves the game folder's as it was; deleting
a save removes it from both.

## Reports

The game can send short reports of how it runs, to make it run well on more computers. It tells you the first time it
starts (or, where the law requires it, asks you first); REPORTS, in Preferences, turns them off.

- **What:** the computer (its model, processor, graphics, memory and system version), the window and settings, how many
  mods are on and a fingerprint of what each changes (never its name), how
  smoothly missions, matches and the menus ran, when in the clock's minute they froze and how busy the computer was
  meanwhile (never with what), and crashes with what led up to them: also when the game froze or ended with no error of
  its own, with what your system recorded of it. When a player can't join your match because
  their game data differs from yours, also which of the game's files differ. A frame log you make with ALT+L goes too,
  without the names under the mouse.
- **When:** each time the game starts; after each mission or multiplayer match of two minutes or more; when an
  internet game's connection ends, a save won't load or a player's game data differs; once a battle is over, for a frame
  log; and at the next start after a crash.
- **Anonymous:** under a random ID your copy of the game makes, with no players' names, folders on your computer, saves,
  chat or addresses. The server keeps the country a report came from, never the IP address.

## Mission Editor

`MCEditor.exe` is the map editor: it makes multiplayer maps and solo missions for Redux HD. It is a rebuild of the
editor on the MechCommander Gold CD, for Windows only. Redux HD's Windows setup installs it beside the game, and you
don't need it to play.

Its guide is [EDITOR.md](EDITOR.md): how to set it up, make a map from start to finish, test it in the game and share
it.
