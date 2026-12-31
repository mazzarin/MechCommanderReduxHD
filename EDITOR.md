# MechCommander Redux HD: the Map Editor

With the map editor, you make maps and missions for MechCommander Redux HD ("Redux HD"). The editor is the program
`MCEditor.exe` on Windows and the app "MechCommander Mission Editor" on a Mac. On a Mac, the editor has some differences.
Refer to [The Editor on a Mac](#the-editor-on-a-mac). You can play the game without the editor.

**Start here**

- [What You Can Make](#what-you-can-make)
- [Install the Editor](#install-the-editor): [The Editor on a Mac](#the-editor-on-a-mac)
- [The Window](#the-window)
- [Make a Match Map](#make-a-match-map)
- [Make a Solo Mission](#make-a-solo-mission)

**The map**

- [The Ground](#the-ground): [Terrain](#terrain), [Height](#height), [Water](#water), [Roads and
  Walls](#roads-and-walls), [Bridges](#bridges), [Forest, Trees and Rocks](#forest-trees-and-rocks)
- [Buildings](#buildings): [Building Settings](#building-settings), [Turrets](#turrets), [Gates](#gates), [Links](#links)
- [Units](#units): [Unit Settings](#unit-settings), [Orders](#orders), [A Sequence of
  Orders](#a-sequence-of-orders), [Equipment](#equipment), [When a Unit Comes into the
  Battle](#when-a-unit-comes-into-the-battle), [The Third Side](#the-third-side)
- [Drop Zones](#drop-zones)

**The mission**

- [Objectives](#objectives)
- [Events](#events): [Make an Event](#make-an-event), [Conditions](#conditions-of-an-event), [Actions](#actions-of-an-event)
- [Mission Settings](#mission-settings): [Time of Day](#time-of-day), [Weather](#weather), [Time Limit](#time-limit),
  [Match Options](#match-options)
- [The Force and the Shop](#the-force-and-the-shop)

**Work with the map**

- [Selection, Copies and Undo](#selection-copies-and-undo)
- [Search and Find](#search-and-find)
- [The Problems Pane](#the-problems-pane)
- [Save and Recover](#save-and-recover)
- [Preview in Redux HD](#preview-in-redux-hd)
- [Give a Map to Other Players](#give-a-map-to-other-players)
- [Make a Campaign](#make-a-campaign)
- [Limits and Compatibility](#limits-and-compatibility)
- [Change One of the Maps of the Game](#change-one-of-the-maps-of-the-game)

**Maps as text**

- [The Text File of a Mission](#the-text-file-of-a-mission): [An Example](#an-example), [The Parts of the
  File](#the-parts-of-the-file), [Buildings](#buildings-in-the-file), [Units](#units-in-the-file),
  [Orders](#orders-in-the-file), [Objectives](#objectives-in-the-file), [Events](#events-in-the-file), [Solo
  Missions](#solo-missions-in-the-file), [Names](#names-in-the-file)
- [The Map Command](#the-map-command): [Commands for a Full Map](#commands-for-a-full-map), [The List of
  Changes](#the-list-of-changes), [Play without a Player](#play-without-a-player)

**Reference**

- [Keyboard Shortcuts](#keyboard-shortcuts)
- [Command-Line Options](#command-line-options)
- [Problems and Solutions](#problems-and-solutions)
- [What Is New](#what-is-new)
- [What the Editor Writes for Scripts](#what-the-editor-writes-for-scripts)
- [Glossary](#glossary)

## What You Can Make

| You make | Players | You use |
|---|---|---|
| A match map | Two teams of players. You can add units that the computer controls. | **Multiplayer Mission Editor** |
| A solo mission | One player against the computer | **Solo Mission Editor** |
| A [campaign](#make-a-campaign) | One player against the computer, in many solo missions | **Campaign Editor** |

A *map* is the ground and the things on it. A *mission* is the data for one battle: the units, the drop zones, the
objectives and the settings. The editor usually saves the two together. The [glossary](#glossary) gives the other terms.

You can also write a mission as [text](#the-text-file-of-a-mission), and make a map with [commands](#the-map-command).
An AI assistant can use the two to make a map for you.

This guide uses these conventions:

- **Bold** text is a name that the editor or Windows shows.
- **File > Open...** is the command **Open...** in the **File** menu.
- "Click" refers to the left mouse button. "Right-click" refers to the right mouse button.
- "NAME" in a file name is the name of your map.

## Install the Editor

### What You Must Have

- The game on your computer. The editor uses the art and the data of the game.
- One source for the files of the editor. The source can be one of these:
  - The MechCommander Gold CD.
  - A disc image of that CD (an `.iso` file).
  - A folder that contains an installed 1998 editor.

You use the source only one time.

### Do the Setup

The game folder is the folder that contains `SYSTEM.CFG`. The Windows setup of Redux HD puts `MCEditor.exe` in the game
folder.

1. If `MCEditor.exe` is not in the game folder, copy it into that folder.
2. If you have the CD, put it in the drive.
3. If you have a disc image, double-click the `.iso` file. Windows shows the image as a new drive.
4. Double-click `MCEditor.exe`. If the files of the editor are not there, the **Mission Editor Setup** box opens.
5. Examine **Copy them from**. If the CD or the image is in a drive, the editor shows that drive.
6. If **Copy them from** is empty, click **Browse...**.
7. Select the drive or the folder of your source.
8. Click **Install**.

The editor then starts. The **Mission Editor Setup** box does not open again.

If your source is the folder of an installed editor, select the folder that contains `Teditor`. You can also select the
`Teditor` folder.

### What Setup Changes in the Game Folder

- It adds the folder `Teditor` with 23 files.
- It adds 6 sound files to `Data\Sound`.
- It makes the file `Teditor\FitAbl.db` from `Teditor\FitAbl.mdb`. The editor keeps its missions in the `.db` file. It
  does not change the `.mdb` file.

Setup does not replace a file that is in the game folder. It does not start a program from the CD. To be safe, make a
copy of the game folder before you make maps.

### Start the Editor

1. Double-click `MCEditor.exe`.
2. Click **Multiplayer Mission Editor** or **Solo Mission Editor**.
3. Click **New Mission** or **Edit Mission**.

Only one editor can be open. If you start the editor again, Windows shows the editor that is open.

### The Editor on a Mac

The editor is the app **MechCommander Mission Editor**. The game puts it in the folder of the app of the game when you start
the game for the first time. The game folder must contain the folder `Teditor` from an [installed editor](#do-the-setup).

1. If you did not start the game before, start it one time. The editor uses the game folder that the game uses.
2. Double-click **MechCommander Mission Editor**.

To use a different game folder, write this in a Terminal, with the path of that folder:

```
open "/Applications/MechCommander Redux HD/MechCommander Mission Editor.app" --args --data "/Games/MechCommander Gold"
```

The menus are in the menu bar of the Mac. For a shortcut with Ctrl, push Command. To zoom, pinch on
the trackpad. As an alternative, hold Command and turn the wheel of the mouse.

On a Mac, you can do these tasks in the window of the editor:

- Make a [new map](#the-new-map-box) for a match or for a solo mission.
- Open a map of the game or a map of yours, with its mission or without it.
- Look at the map and the **Tactical Map**.
- Change the ground: paint terrain, put roads, walls and bridges, and change the height.
- Put buildings, units and drop zones on the map. Select, move, turn, copy and delete them.
- Link and damage buildings.
- Change the [settings of a unit](#unit-settings), with its [orders](#orders) and its [equipment](#equipment).
- Set the [objectives](#objectives) of each team.
- Make the [events](#events) of a mission.
- Set the time of day and the weather.
- Write the description of a match map and the briefings.
- Change the settings of each team or of a solo mission, the third side, the time limit and the match options.
- Set the starting force and the shop of a solo mission, with the equipment of each unit.
- Undo and redo.
- [Find](#search-and-find) a thing on the map, and examine the [problems](#the-problems-pane).
- Save the map and its mission, and [recover](#recover-a-map) a mission after the editor stops.
- Look at a match map [in the game](#preview-in-redux-hd).
- Write a file of the map [for other players](#give-a-map-to-other-players).

The window on a Mac has these differences:

- The editor keeps the size of the window, the theme and the positions of the panes for the next start.
- You can [move and close the panes](#move-and-close-the-panes). But a pane is always attached to an edge of the map or to
  another pane, and its title does not have a pin.
- The box of **Mission > Description** shows 8 lines of the text. To see more lines, turn the wheel of the mouse.
- If you start the editor again for the same game folder, a message tells you that the editor is open.
- **Write Distribution File...** asks for **Made by**, **Version** and the type of the file first. Then it asks for the
  folder and the name. There is no sound. The status bar shows "Wrote" and the name of the file.

The window on a Mac does not have these functions of this guide:

- The **Mission Editor Setup** box
- The keys F7 and F8, which change the brightness of the picture
- **Help** in the menu of the right button and the keys Shift+F1. To open this guide, push F1.

## The Window

![The window of the editor. Numbers show its eight parts.](docs/editor/window.png)

| Number | Part | Function |
|---|---|---|
| 1 | Menus | They contain the commands of the editor. |
| 2 | Standard toolbar | It contains the file, undo, height and grid commands. |
| 3 | Main toolbar | It contains the tools. |
| 4 | Map | You make the map here. |
| 5 | **Tactical Map** | It shows all of the map. |
| 6 | **Map Features** | It contains the things that you put on the map. |
| 7 | **Problems** | It shows what is wrong with the map. |
| 8 | Status bar | It shows messages and values. |

The **Problems** pane is closed when you start the editor for the first time. To open it, click **View > Problems**.

To open this guide in your browser, push F1. To open the part about the tool that you use, push Shift+F1.

### The Toolbars

![The toolbars. Each of the 23 buttons has a number.](docs/editor/toolbars.png)

| Number | Button | Function |
|---|---|---|
| 1 | **New** | Makes a new map. |
| 2 | **Open** | Opens a map. |
| 3 | **Save** | Saves the map and its mission. |
| 4 | **Undo** | Cancels the last change. |
| 5 | **Redo** | Does the canceled change again. |
| 6 | **Set Height** | Gives the selected ground one height. |
| 7 | **Display Grid** | Shows or hides the lines between the tiles. |
| 8 | **Select** | Selects and moves things. |
| 9 | **Select Area** | Selects all the things in a rectangle. |
| 10 | **Drag View** | Moves the view when you drag the map. |
| 11 | **Zoom In** | Shows a smaller part of the map, but larger. |
| 12 | **Zoom Out** | Shows a larger part of the map, but smaller. |
| 13 | **Spray Trees** | Puts random trees on the map. |
| 14 | **Erase** | Removes things from the map. |
| 15 | **Rotate** | Turns a building, a drop zone or a unit. |
| 16 | **Raise Vertex** | Raises the ground. |
| 17 | **Lower Vertex** | Lowers the ground. |
| 18 | **Make Hilly** | Makes the ground rough. |
| 19 | **Flatten** | Makes the ground flat. |
| 20 | **Link Buildings** | Connects a control building or a power station to its buildings. |
| 21 | **Unlink Buildings** | Removes these connections. |
| 22 | **Damage** | Shows a building, a wall or a bridge as damaged. |
| 23 | **Repair** | Removes that damage. |

To stop a tool, push Esc. The editor goes to the **Select** tool.

### Move the View

- To move the view, use the scroll bars. You can also click a position on the **Tactical Map**.
- To drag the view, push the Spacebar. Then drag the map. To stop, push Esc.
- To zoom, push + or -. There are three zoom levels.
- To zoom at a position, click **Zoom In** or **Zoom Out** in the toolbar. Then click the position.
- To show or hide the lines between the tiles, push G.
- To make the picture of the map darker, push F7. To make it lighter, push F8. The editor keeps this setting.

When you drag with a tool near the edge of the window, the map scrolls.

### Colors on the Map

| Color | What it shows |
|---|---|
| Green corners | A thing of Team 1 (**Allied** in a solo mission) |
| Red corners | A thing of Team 2 (**Enemy** in a solo mission) |
| Dark orange corners | A thing of the third side |
| Light orange corners | A target of an objective |
| Yellow | The selected ground or the selected thing |
| Blue cells | The ground below a building. They show only with the grid. |

A neutral building has no colored corners.

### Map Features

**Map Features** has a search box and five pages:

| Page | What it contains |
|---|---|
| **Terrains** | The surface of the ground: grass, dirt, water, concrete and more |
| **Overlays** | Things on a tile: forest, walls, roads, bridges and rocks |
| **Force** | Overlay pieces in an exact shape |
| **Buildings** | Buildings, turrets and gates |
| **Units** | 'Mechs and vehicles |

To put a thing on the map, click its picture. Then click the map. To stop, push Esc.

On **Force**, **Buildings** and **Units**, the list above the pictures selects the group. On **Buildings** and
**Units**, the options below the list select the side. For 'Mechs, the options **A**, **W** and **J** select the
variant.

### The Status Bar

| Value | What it shows |
|---|---|
| "3 problems" | The number of problems. Click it to open the **Problems** pane. |
| Text at the left | The function of the menu item below the pointer. When you select something on the map for a box, the text tells you what to click. |
| Cell | The column and the row of the cell below the pointer. The [text file](#positions-on-the-map) of a mission uses these numbers. |
| x, y | The position of the pointer, in meters from the center of the map |
| z | The height of the ground below the pointer, in meters |
| Block, Vertex | The position numbers of the building or unit below the pointer |
| Delta | The distance between the last two clicks. One tile is 128. |
| Range | How many tiles a unit can see from this height at the time of day of the mission |
| Area | The number of the movement area |
| "NIGHT, LIGHT SNOW" | The time of day and the weather |
| "UNITS 29" | The number of units that the computer controls. Only a match map shows it. |
| "TURRETS 12" | The number of turrets. Only a match map shows it. |
| "ANY GAME" | What the game of each player must have. Only a match map shows it. Refer to [Limits and Compatibility](#limits-and-compatibility). |

### Move and Close the Panes

- To move a pane, drag its title. You can attach it to an edge, or put two panes together.
- To change the size of a pane, drag its edge.
- To close a pane, click the X in its title.
- To hide a pane at the edge of the window, click the pin in its title.
- To show a pane or a toolbar again, click its name in the **View** menu.

To stop the movement of a pane or of an edge on a Mac, push Esc before you release the button of the mouse.

The editor keeps the positions for the next start. On Windows, it keeps different positions for each scale of the screen.

### Light and Dark Themes

The editor starts with the light or dark mode of Windows. To change the theme, click **View > Dark Theme**. The editor
keeps this change until you close it. On a Mac, it also keeps the change for the next start. If a Windows contrast theme
is on, the editor uses the colors of that theme.

## Make a Match Map

This procedure makes a full match map. Each step refers to the section that gives more data.

1. Start the editor.
2. Click **Multiplayer Mission Editor**.
3. Click **New Mission**.
4. Set the options of the [new map](#the-new-map-box). Then click **OK**.
5. Paint the [terrain](#terrain).
6. Set the [height](#height) of the ground.
7. Add [roads and walls](#roads-and-walls), [bridges](#bridges) and [forest](#forest-trees-and-rocks).
8. Add [buildings](#buildings).
9. [Link](#links) the control buildings.
10. Put 3 [drop zones](#drop-zones) for Team 1 and 3 for Team 2.
11. Set the [objectives](#objectives) of the two teams.
12. Set the resource points and the drop weight in the [settings](#mission-settings) of the two teams.
13. Click **Mission > Description**. Then type a text about the map for the players.
14. If the match must have computer units, add [units](#units).
15. Repair each problem that the [Problems pane](#the-problems-pane) shows.
16. [Save](#save) the map.
17. [Examine the map in the game](#preview-in-redux-hd).

The game then shows the map in its list of maps. A new match map has one objective for each team: **Destroy All
Enemies**.

### The New Map Box

![The New Map box.](docs/editor/new-map.png)

| Option | Function |
|---|---|
| **Size in Tiles** | Sets the size: **120**, **180** or **240** tiles on each side. |
| **Locale** | Selects the terrain set: **Port Arthur** or **Cermak**. The set gives the art of the ground and the buildings. |
| **Terrain** | Selects the first surface: **Grass** or **Dirt** (Port Arthur), **Sand** or **Ash** (Cermak). |
| **Water Coverage** | Sets the quantity of water, from 0 to 100. |
| **Forest Coverage** | Sets the quantity of forest, from 0 to 100. |
| **Hill Coverage** | Sets the quantity of hills, from 0 to 100. |

Water and forest together cannot be more than 100. Water and hills together cannot be more than 100. If you increase one
of them, the editor decreases the other. To start with flat and empty ground, set the three sliders to 0.

> **CAUTION:** Select the correct size before you click **OK**. You cannot change the size of a map after that.

## Make a Solo Mission

1. Start the editor.
2. Click **Solo Mission Editor**.
3. Click **New Mission**.
4. Set the options of the [new map](#the-new-map-box). Then click **OK**.
5. Make the [ground](#the-ground).
6. Add [buildings](#buildings).
7. Add enemy [units](#units).
8. Give [orders](#orders) to the units.
9. Put 1 to 3 [drop zones](#drop-zones) on the map.
10. Set 1 to 8 [objectives](#objectives).
11. Set the [supplies of the player](#mission-settings).
12. In the same box, click **Player Briefing...**. Then type the texts of the briefing.
13. Set the [units, pilots and parts](#the-force-and-the-shop) of the player.
14. Repair each problem that the [Problems pane](#the-problems-pane) shows.
15. [Save](#save) the mission.

The game then shows the mission in SOLO MISSIONS, below "Your missions".

## The Ground

The ground is a grid of tiles. The corner of a tile is a *vertex*. Each vertex has a height from 0 to 128. The height of
the four vertices gives the slope of the tile.

You can change the ground in two ways:

- **With a tool:** make sure that no ground is selected. Click a picture or a tool. Then drag on the map.
- **On a selection:** first [select](#selection-copies-and-undo) the tiles. Then click a picture or a tool. The editor
  changes all the selected tiles in one step.

If a picture is gray, you cannot use it on the selected tiles.

### Terrain

1. Click the **Terrains** page.
2. Click a terrain.
3. Drag on the map to paint.

| Terrain | What to know |
|---|---|
| **Dirt**, **Grass**, **Rough Grass** (Port Arthur) | The editor blends their edges. |
| **Ash**, **Sand**, **Rough Sand** (Cermak) | The editor blends their edges. |
| **Mountain**, **Fungus** (Cermak) | You cannot paint them near ground with a height of 0. |
| **Cliffs** | They raise the tile. Buildings and units cannot stand on them. |
| **Water**, **Sludge** (Cermak) | Refer to [Water](#water). |
| **Concrete**, **Tarmac** (Cermak), **Crops** | They make the tile flat. You cannot paint them on water or forest. |

### Height

| To do this | Use this |
|---|---|
| Raise the ground by 1 | **Raise Vertex**, or the Up Arrow key |
| Lower the ground by 1 | **Lower Vertex**, or the Down Arrow key |
| Make small random hills | **Make Hilly** (H) |
| Make the ground flat | **Flatten** (F) |
| Set an exact height | **Set Height** |

To make a hill:

1. Click **Tools > Raise Vertex**.
2. Click near the corner of a tile. The height there increases by 1.
3. Drag on the map to raise more of the ground.

To set an exact height:

1. Select the tiles.
2. Click **Set Height** in the toolbar.
3. Type a **Height** from 0 to 128.
4. Click **OK**. To see the result before you close the box, click **Apply**.

The height changes by a maximum of 2 between a tile and the next tile. If a slope is too steep, the editor also moves the
adjacent ground. For example, a hill of 8 more than its ground has a slope of 4 tiles on each side. If a building cannot stand on the new slope, the
editor removes it. If the building is a target, the editor asks you first. If you click **No**, the ground does not
change.

**Flatten** on one tile uses the lowest corner of the tile. **Flatten** on a selection uses the average height.

### Water

1. Click the **Terrains** page.
2. Click **Water**.
3. Drag on the map.

The editor gives the tile and the ground around it one level. A lake can be at each height. You cannot put water on a
tile that has a building.

The adjacent tiles become the shore. Roads, walls and buildings cannot be on the shore. Keep a minimum of 2 tiles between
the water that you paint and a road along it.

A shore has one type of ground. If you paint dirt or grass adjacent to the water, the ground can change along the full
shore. **Undo** puts all of it back.

### Roads and Walls

1. Click the **Overlays** page.
2. Click a road, a wall or a runway.
3. Drag on the map to make a line.

Each piece connects to the adjacent pieces of the same type. You cannot put these pieces on water.

The **Force** page has the same overlays in 16 exact shapes. A piece from this page stays as it is. The editor does not
change it to connect it to the adjacent pieces. If the automatic shape is not correct, use this page.

### Bridges

**Overlays** has two pictures of a bridge, one for each direction.

1. Click the picture with the correct direction.
2. Click each tile that the bridge must cross. Start and end on the shore tiles, not on the first tile of water.

The ends of a bridge connect to a road. Units can use a bridge only from its ends. If a bridge ends in the water,
units go around it.

For the [map command](#the-list-of-changes), `Bridge 1` goes along a column, and `Bridge 2` goes along a row.

### Forest, Trees and Rocks

- **Forest** fills a tile. You cannot put it on water, concrete, crops, a different overlay or a building.
- **Rocks** can be on all tiles.
- **Spray Trees** (T) puts single trees at random positions around the pointer. You cannot put them on concrete or
  crops.

Do not put forest where units, buildings or drop zones must stand.

### Erase Things

1. Click **Tools > Erase** (E).
2. Click a thing on the map. To remove many things, drag across them.

**Erase** removes buildings, units, drop zones, forest, roads and walls. It does not remove the terrain.

If the thing is a target, the editor asks you first:

- **Yes** also removes an objective that has this target. A unit that has this target gets the order **Attack**.
- **No** keeps the thing.

## Buildings

### Put a Building on the Map

1. Click the **Buildings** page.
2. Select a group in the list.
3. Select a side: **Team 1**, **Team 2**, **Third side** or **Neutral**. In a solo mission, the sides are **Allied**,
   **Enemy** and **Neutral**.
4. Click the picture of the building.
5. Push the Left Arrow or the Right Arrow key to turn the building.
6. Move the pointer to the position. If the building is green, it can stand there. If it is red, it cannot.
7. Click the map.

A building or a unit cannot stand on:

- Water (but some buildings can stand on it)
- Cliffs or steep ground
- Forest, walls, bridges or fissures
- A tile that is full
- The edge of the map (the first 4 cells)

A tile has 3 × 3 cells, and it can contain a maximum of 8 buildings and units.

### Change a Building

- To turn a building, right-click it. Then click **Rotate Building**.
- To change its side, right-click it. Then click the new side.
- To show it as damaged, click **Tools > Damage**. Then click the building. **Tools > Repair** removes the damage.

The menu does not show the sides if a control building or an objective uses the building. It also does not show them for
buildings that cannot have a side.

If you change the side of a control building, its linked buildings change with it.

### Building Settings

To open the settings, double-click the building with the **Select** tool. You can also right-click the building. Then click
**Building Settings**. The menu does not show it for a building that has no settings.

| Field | Function |
|---|---|
| **Name for the Player** | The name that a player sees when the pointer is on the building, a maximum of 40 characters. If it is blank, the player sees the name of the type. |
| **Names in the Game** | The names that the game has for buildings, such as **Sensor Power**. The name that you select goes into **Name for the Player**. The game shows it in the language of the player. |
| **Animation at Start** | The animation that the building shows from the start, such as a power plant that operates. [These types](#buildings-in-the-file) have animations. |
| **Parts at Capture** | The parts that the player gets for the capture of the building. Only a solo mission has them. |

If the game shows no name for a building, the first two fields are gray. For a gate, only **Names in the Game** is gray. If
the type has no animations, **Animation at Start** is gray. If units cannot capture the building, **Parts at Capture** is
gray. In a match map, it is always gray.

To set the parts that the player gets:

1. In the settings of the building, click **Salvage...**.
2. In **Search**, type a part of a name.
3. Select a line below it. Then click **Add**.
4. Below **Player gets at capture**, select the new line.
5. Type the **Number**. The maximum is 255.
6. Click **OK**.

### Turrets

1. On the **Buildings** page, find a turret. You can type "turret" in the search box.
2. Put the turret on the map.
3. Put a **Turret Control** on the map.
4. [Link](#links) the **Turret Control** to the turret.

### Gates

A gate goes in the center of a tile. It replaces a wall on that tile.

1. Make a wall.
2. Put the gate on the tile of the wall where units must go through.
3. Put a gate control on the map.
4. [Link](#links) the gate control to the gate.

### Links

A control building controls the buildings that you link to it.

| Control building | Linked buildings |
|---|---|
| Turret control | Turrets |
| Gate control | Gates |
| Sensor control | Sensor towers |
| Power station | Turret controls, sensor controls, turrets and sensor towers |

To link one building to its control or its power station:

1. Right-click the building. Then click **Link to a Control or Power Station**. A dashed line connects it to the pointer.
2. Click the control or the power station.
3. Push Esc to stop.

To link many buildings to one control building:

1. Right-click the control building. Then click **Link Buildings to This**.
2. Click each building that it must control.
3. Push Esc to stop.

You can also use the tool:

1. Click **Tools > Link Buildings** (L). Dashed lines show the links that the map has.
2. Click the control building.
3. Click each building that it must control.

With the tool, you can also click a turret, a gate or a sensor tower first. Then click its control or its power station.

A building can have only one control. A linked building goes to the side of its control.

A power station gives power to the buildings that you link to it. When it is destroyed, they stop:

- A building can have a control and a power station. The editor links it to only one power station. In
  [the mission's file](#buildings-in-the-file), you can give it more: it stops when one of them is destroyed.
- A building keeps its side when you link it to a power station, and when you change the side of the station.
- When you link a control to a power station, the buildings of that control stop too.
- When you link a turret or a sensor tower to a power station, its control does not stop.
- **Main Power (Off)** and **Auxiliary Power (Off)** are power stations too, if you link buildings to them.

During the battle, the linked buildings also go to the new side of their control. For example, a unit captures a turret
control. Its turrets then fight for the team of that unit. An [event](#events) that changes the side of a control does
the same.

To remove all the links of a building, right-click it. Then click **Remove Links**.

To remove links with the tool:

1. Click **Tools > Unlink Buildings** (U).
2. Click the linked building. To remove all the links of a control building, click the control building.
3. If a dashed line stays on the building, click the building again. A building with a control and a power station has two
   links, and each click removes one.

## Units

A unit is a 'Mech or a vehicle that the computer controls. The players bring their units through the drop zones.

### Put a Unit on the Map

1. Click the **Units** page.
2. Select a group in the list, such as **Mechs: Clan**.
3. Select a side: **Team 1**, **Team 2** or **Third side**. In a solo mission, the sides are **Allied** and **Enemy**.
4. For a 'Mech, select the variant **A**, **W** or **J**.
5. Click the picture of the unit.
6. Click the map.

A new unit has the order **Attack**. A heavy 'Mech starts with a better pilot than a light 'Mech.

A solo mission can also have Elementals. They are in the group **Infantry**. An Elemental always has the same weapons,
and it cannot use a repair bay.

### Unit Settings

![The settings of a Bulldog with three orders. The Bulldog patrols until something hits it.](docs/editor/unit-settings.png)

To open the settings, double-click the unit. The title of the box is the name of the unit.

| Field | Function |
|---|---|
| **Alignment** | The side of the unit |
| **Variant** | The weapon variant. Only 'Mechs have it. |
| **Color** | The paint colors |
| **Pilot** | The skill of the pilot: **Green**, **Regular**, **Veteran** or **Elite**. A vehicle has a **Vehicle Crew**. |
| **Equipment** | The weapons and the sensors of the unit. Refer to [Equipment](#equipment). |
| **In play from the start**, **Comes in at**, **Asleep until woken**, **Out of play** | [When the unit comes into the battle](#when-a-unit-comes-into-the-battle) |
| **Orders** | The list of the orders of the unit. Refer to [A Sequence of Orders](#a-sequence-of-orders). |
| **Goes for repairs at (%)** | When the unit goes to a repair bay. Refer to [Repairs](#repairs). |
| **Own script** | The name of a script that you wrote for the unit. Refer to [Write Scripts](#write-scripts). |
| **Focus fire** | The unit prefers the enemy that most units of its side fire at. Refer to [Focus Fire](#focus-fire). |
| "Unit 0x382" | The number of the unit in the mission. A script uses this number. |

The other fields show the order that you select in the list:

| Field | Function |
|---|---|
| **Order** | What the unit does. Refer to [Orders](#orders). |
| **Engage Radius** | How near an enemy must be before the unit attacks: **Zero**, **Short** (150 m), **Medium** (350 m) or **Long** (650 m) |
| **Tactic** | How the unit attacks, such as **Attack rear**, **Fire from long** or **Flank left**. |
| **Move Speed** | **Walk** or **Run** |
| **Chase (blank for 650 m)** | How far the unit goes after an enemy, 275 to 10,000 meters. It cannot be less than the **Engage Radius**. |
| **Least Enemy Value** | The unit attacks only an enemy that has this value or more, 1 to 10,000. If it is blank, the unit attacks all enemies. Refer to [The Value of an Enemy](#the-value-of-an-enemy). |

If the unit is a target of objectives, a new alignment removes them. If the unit is the target of a different unit, that
unit gets the order **Attack**. The editor asks you first, and does this when you click **OK**. If the orders of the unit
are not correct for its new side, the editor asks you, and **Attack** replaces them.

### Orders

| Order | What the unit does |
|---|---|
| **Attack** | It attacks enemies in its engage radius. |
| **Sentry** | It attacks enemies near its start position. Then it goes to that position again. |
| **Guard** | It attacks enemies near a structure. |
| **Go To** | It moves along a path and stays at the end. It stops to attack enemies. |
| **Patrol (loop)** | It moves along a path. From the last point it goes to the first point, and does this again. |
| **Patrol (linear)** | It moves to the end of a path and to its start, again and again. |
| **Destroy Structure** | It moves to a structure and attacks it. |
| **Destroy Unit** | It moves to a unit and attacks it. |
| **Ambush** | Sensors do not find it until the fight starts. |
| **Escort** | It moves with a unit of its side. |
| **None** | It does not move and it does not attack. |
| **Withdraw** | It moves to the nearest edge of the map, and leaves the battle there. It fires when it moves. |
| **Start Over** | It does its orders again, from the first. |

Some orders have more fields:

| Field | Function |
|---|---|
| **Delay (sec)** | How many seconds the unit waits before it moves |
| **Move & Fire** | The unit fires when it moves. It does not stop to fight. |
| **Path (Enter to Finish)** | The points that the unit moves through |
| **Structure** | The building, wall or bridge |
| **Units** | The unit to attack or to escort |
| **Relative Direction** | The side of the unit where the escort stays, such as **Ahead** or **Behind left**. It turns with the unit. |
| **Rounds (0 for no end)** | How many times the unit does its patrol |

To give a target:

1. Select **Guard**, **Destroy Structure**, **Destroy Unit** or **Escort**.
2. Click the **...** button. The box closes, and the map shows.
3. Click the target on the map. The box opens again.

To remove a target, right-click its field.

**Destroy Structure** also accepts a wall or a bridge. Use it to make a unit open a wall for the units that come after
it. The target must not be a building of the same side.

To give a path:

1. Select **Go To**, **Patrol (loop)** or **Patrol (linear)**.
2. Click the **...** button.
3. Click each point of the path on the map, in sequence. A path can have 16 points.
4. If a point is wrong, push Backspace to remove it.
5. Push Enter. To keep the previous path, push Esc.

A unit cannot go to a point on water, on a cliff, on a building or in a [corner of the map](#positions-on-the-map). The
[Problems pane](#the-problems-pane) shows such a point.

### A Sequence of Orders

A unit can have a maximum of 16 orders. It does them one after the other. The list **Orders** shows them with their
numbers.

1. In the list **Orders**, select the order before the new order.
2. Click **Add**. The new order is **Go To**.
3. Select the **Order**.
4. Set the fields of the order.
5. In the list, select the order before it again.
6. Set the condition that ends that order.

To change the sequence, use **Up** and **Down**. To remove an order from the list, click **Remove**.

An order ends when one of these conditions occurs:

| Field | The condition |
|---|---|
| **End After (sec)** | The unit did the order for this number of seconds. |
| **End When Hit** | A weapon hits the unit. |
| **End at Enemy Within (m)** | An enemy is nearer than this distance. On a match map, a unit of the third side does not count. |
| **End at Health (%)** | The damage decreases the health of the unit to this value. |
| **End When Destroyed** | Weapons destroy the unit, building, wall or bridge in this field. A unit that withdraws also counts. |
| **End When Captured** | A team captures the building in this field. |

These orders also end without a condition:

| Order | When it ends |
|---|---|
| **Go To** | The unit is at the end of its path. |
| **Patrol (loop)**, **Patrol (linear)** | The unit did all its **Rounds**. In one round of **Patrol (linear)**, the unit goes to the end of the path and to its start again. |
| **Destroy Structure**, **Destroy Unit** | Weapons destroy the target, or the target withdraws. The order also ends if the unit cannot attack the target from the nearest position that it can go to. |
| **Guard**, **Escort** | Weapons destroy the structure or the unit. **Escort** also ends when the unit withdraws. |
| **Ambush** | A weapon hits the unit, or an enemy is nearer than 125 m. |

**Attack**, **Sentry**, **None** and a patrol with 0 **Rounds** continue until a condition occurs. If one of them has an
order after it, you must set a condition.

- After its last order, the unit attacks enemies from its position. To give it all its orders again, make **Start Over**
  the last order.
- The **Delay (sec)** of the first order starts with the mission. For the other orders, it starts when the order
  before it ends.

For example, a unit has these three orders:

1. **Go To**, with a path to a gate
2. **Sentry**, with 60 in **End After (sec)**
3. **Destroy Structure**, with a building

The unit goes to the gate and stays there for one minute. Then it goes to the building and attacks it.

### Repairs

A damaged unit can go to a repair bay. Without this setting, it continues to fight.

1. Put a **Mech Repair Bay** for 'Mechs or a **Vehicle Repair Bay** for vehicles on the map.
2. Right-click the bay. Then click the side of the unit.
3. Open the settings of the unit.
4. In **Goes for repairs at (%)**, type a number from 1 to 99. For example, type 40.

When the unit has 40% of its strength or less, it stops its order. It goes to the nearest bay of its side. If a different
unit is in the bay, the unit waits. After the repair, it continues with its order.

- The unit fires when it moves to the bay.
- A unit with the order **None** or **Withdraw** does not go to a bay.
- If an enemy destroys or captures the bay, the unit goes to a different bay. If there is no other bay, it continues with
  its order.
- The bay does not replace weapons or arms that the unit lost.
- Only the units of the map use this setting. The units of the players use a **Mech Repair Bay** as before. They cannot use
  a **Vehicle Repair Bay**.

### Focus Fire

Each unit selects its own target, usually the enemy that is nearest to it. A unit that focuses its fire prefers the enemy
that most units of its side fire at. A group with this setting is more dangerous: it destroys its first targets sooner.

1. Open the settings of the unit.
2. Select **Focus fire**.
3. Click **OK**.
4. Do this for each unit of the group.

- The unit prefers only an enemy that its weapons can hit from its position. It does not go to a different enemy for this.
- The preference is not absolute. A unit can stay on an enemy that is much nearer to it.
- All the units of its side on the map count, and not only the units with this setting. The units of the players do not
  count.
- The setting has no effect while a unit has the order **Destroy Unit**.

### Equipment

![The equipment of a Centurion.](docs/editor/equipment.png)

The button below **Equipment** shows **Stock...** if the unit has the parts of its variant. It shows **Custom...** if
you changed them.

1. In the settings of the unit, click the button below **Equipment**.
2. To add a part, select it in the list at the right. Then click **Add**.
3. To remove a part, select it below **Unit carries**. Then click **Take One Off**.
4. To use the parts of the variant again, click **Stock**.
5. Click **OK**.

To find a part, type a part of its name in **Search**. The top of the box shows how many tons are free.

You can change the weapons, the sensor, the ECM and the probe. A weapon always has its ammunition. You cannot
change the armor, the engine, the heat sinks and the jump jets of the variant.

The rules are the same as for a refit in the game. A unit can have one sensor, one ECM, one probe and 32 weapons. A 'Mech
must also have room for the weapons and their ammunition. If the unit cannot have the parts, the box shows the cause and
**OK** is gray.

To change many units in one step, first select them all. They must have the same type and the same variant. Then
double-click one of them.

### When a Unit Comes into the Battle

| Option | Result |
|---|---|
| **In play from the start** | The unit is on the map when the mission starts. |
| **Comes in at** | The unit comes in after this time. Type minutes and seconds, such as "3:00". The maximum is "99:59". |
| **Asleep until woken** | The unit is on the map without power. An [event](#events) can give it power. |
| **Out of play** | The unit stays out of the battle. Only an [event](#events) or a script that you write can bring it in. |

### The Third Side

A match map can have a third side. The computer controls it. Its buildings, turrets and units fight one team or the two
teams. A solo mission has no third side.

1. Click **Mission > Third Side...**.
2. Type a **Name**. If you type no name, the name is Renegades.
3. Below **Fights**, select **Both teams**, **Alongside Team 1** or **Alongside Team 2**.
4. Click **OK**.
5. Put buildings and units on the map with the side **Third side**.

**Alongside Team 1** makes the third side an ally of Team 1. It then fights only Team 2.

## Drop Zones

The units of a player come into the battle at a drop zone. Each team of a match map must have 3 drop zones. A solo
mission must have 1 drop zone, and it can have 3.

1. Click **Mission > Drop Zones - Team 1**. In a solo mission, click **Mission > Drop Zones**.
2. Click the map at each position.
3. For Team 2 of a match map, click **Mission > Drop Zones - Team 2**. Then do step 2 again.

If a team has 3 drop zones, its command is gray.

Four units can start at a drop zone: one at the position itself, and three that make a square with it. The map shows an
arrow for each of them. The arrow points in the direction that the unit faces.

If one of the four starts where units cannot go, the [Problems pane](#the-problems-pane) shows a warning. In a map of the
game, it shows this only for the drop zones that you change.

To change this direction or the square, double-click the drop zone with the **Select** tool. You can also right-click it.
Then click **Drop Zone Settings**:

| Field | Function |
|---|---|
| **Direction Units Face** | The direction that the four units face. North is the top of the screen. |
| **Direction of the Square** | The direction from the first unit to the three other units |

To change more than one drop zone, [select](#select) them first. Then right-click one of them. If a field is blank, the
drop zones have different directions. The direction of each drop zone stays the same until you select one in the field.

## Objectives

An objective tells a team what to do to win. A solo mission can have 8 objectives. The two teams of a match map can have
8 together.

![The Objectives box of Team 1. Two of its four rows have an objective.](docs/editor/objectives.png)

1. Click **Mission > Objectives - Team 1**. In a solo mission, click **Mission > Objectives**.
2. Select the objective in the first list.
3. Type a **Description** of 44 characters or less. The player reads this text in the game.
4. If the objective has a target, click the **...** button. Then click the target on the map. An empty line for the next
   target shows below it. An objective can have 3 targets.
5. Set the options of the objective.
6. To set a number, a time limit or a reward, click **More...**. The line below the objective shows these settings.
7. To see objectives 5 to 8, click **Objectives 5 to 8**.
8. Click **OK**.
9. For a match map, do this procedure again for Team 2.

| Objective | What the team must do |
|---|---|
| **Destroy All Enemies** | Destroy all enemy units. |
| **Destroy Units** | Destroy 1 to 3 units. |
| **Destroy Buildings** | Destroy 1 to 3 buildings. |
| **Guard Units** | Keep 1 to 3 units safe. |
| **Guard Buildings** | Keep 1 to 3 buildings safe. |
| **Capture Units** | Capture 1 to 3 units. |
| **Capture Buildings** | Capture 1 to 3 buildings. |
| **Move to Area** | Move to a location. The map shows a flag there. |
| **Hold Buildings** | Have 1 to 3 buildings when the time limit ends, or when the team destroys all enemies. |
| **Destroy Enemies** | Destroy a number of enemy units, or all enemy units of one type. |
| **Let No Enemy Leave** | Do not let enemy units withdraw. |
| **Guard Force** | Keep a number of units of one force safe. |

| Option | Function |
|---|---|
| **Primary** | The team must complete this objective to win. If you clear the option, the objective is secondary. |
| **Marker** | The game shows the position of the objective. |
| **Complete Previous** | The team must first complete the objective above this one. |

**More...** has these settings. A setting that the objective cannot use is gray.

| Setting | Function |
|---|---|
| **Number** | How many of the units or buildings are necessary. If it is blank, all are necessary. But in a solo mission, **Guard Units** without a number guards only the first unit. If one of its units joins the player, all are necessary. **Guard Force** fails when the force has fewer units. **Let No Enemy Leave** fails when this number of units withdraws. |
| **Unit Type** | The type of the units. This setting is only for a solo mission. |
| **Force** | The force to guard: **Own**, **Allies** or **Enemies**. A match map has no allies. |
| **Who Must Be There** | The units that must be in the area: **One Unit**, **All Units** or **All Allies**. |
| **Radius** | The radius of the area, in meters. |
| **Time Limit** | The time for this objective, in minutes. At the end of the time, the guard objectives and **Let No Enemy Leave** are complete. **Hold Buildings** is complete if the team has the buildings. All other objectives fail. |
| **Reward** | The resource points that the player gets for this objective. This setting is only for a solo mission. |
| **Withdrawn Count** | A unit that withdraws is the same as a destroyed unit. |
| **Clear of Enemies** | The team cannot complete **Move to Area** when enemies are near. |
| **Lost Once Primaries Are Won** | This secondary objective fails if the primary objectives are all complete before it. |

To remove an objective, select **None**. The first objective cannot be **None**.

A guard or hold objective continues until a time limit. Set a time limit for the objective or for the mission.

For an objective that only an [event](#events) can complete, select **Decided by Events**.

## Events

An event makes something occur during the battle. For example, a unit gets power when an enemy comes near. Or a gate
closes when a building falls.

![The Events box. The event "team 1 at the depot" occurs when a unit of Team 1 comes near the headquarters. It has four actions.](docs/editor/events.png)

An event has three lists. Each line of a list is a sentence.

| List | Function |
|---|---|
| **When** | The event occurs at the moment when all of these conditions are true. |
| **Only if** | The game examines these conditions only at the moment of **When**. If one of them is not true, the event does not occur. An empty list shows **Always**. |
| **Do** | The actions. They occur in the sequence of the list. |

### Make an Event

1. Click **Mission > Events...**.
2. Below the list of events, click **Add**. Then type a name.
3. Below **When**, click **Add...**.
4. Select the type of the condition.
5. Set its values. The line at the bottom of the box shows the condition as a sentence.
6. Click **OK**.
7. Below **Do**, click **Add...**. Then do steps 4 to 6 again for the action.
8. If it is necessary, add conditions to **Only if**.
9. To let the event occur more than one time, change the list next to the name:

   | Selection | The event occurs |
   |---|---|
   | **Happens once** | One time |
   | **Happens each time** | Each time that the conditions of **When** become true |
   | **Happens all the while** | Again and again, while the conditions are true. Only a solo mission has this. |

   **Happens each time** is not for an event that puts salvage in a building. **Happens all the while** is for actions
   that keep something as it is, such as a gate that stays open. The box tells you if an action is not for it.

10. Click **OK**.

To change a line, double-click it. To change the sequence of the events or the lines, click **Up** and **Down**. **Copy**
makes an equal event. If a name has letters that the box cannot show, change it in the
[file of the mission](#events-in-the-file).

To select a building, a unit or a position, click **Pick on Map...**. Then click it on the map. The box
closes until the click. To open the box again without a selection, push Esc. If a building has no name, the editor gives
it one, such as "Radar Tower 2".

A red sign shows a mistake. You cannot save the map before you correct it. A yellow sign shows a line that can have no
effect. You can save the map with it. The text at the bottom of the box and the [Problems pane](#the-problems-pane) tell
you what is not correct.

### Conditions of an Event

| Condition | It is true when |
|---|---|
| **Units are near a place** | Units of a force are near a building or a position. You set the distance and the number of units. |
| **A building is damaged** | The damage of the building is this percentage or more. |
| **Buildings are destroyed** | The battle destroyed all the buildings, or a number of them. You can also select walls and bridges. |
| **Few units are left** | A force has this number of units, or fewer. |
| **A building is captured** | A force captures the building. |
| **The mission has run for a time** | This time after the start of the mission |
| **Little time is left** | This time before the end of the mission |
| **Another event has happened** | That event started, or started some seconds before. |
| **An objective is done or failed** | The objective is a success or a failure. |
| **Units are fighting** | One or more of the computer units that you select have a target. You set the number of units. |
| **Any of these** | One or more of a list of conditions are true. |
| **By chance** | The event occurs in this percentage of the battles. Only the list **Only if** has this condition. |

To make a condition true when it is false, and false when it is true, select **Not**.

A solo mission also has these conditions:

| Condition | It is true when |
|---|---|
| **Units are lost** | Units of a force are destroyed, captured or withdrawn. You set the number of units. |
| **A switch is on or off** | The [switch](#switches-counters-and-timers) is on, or it is off. |
| **A counter has a number** | The counter has this number, or more, or less. |
| **A timer runs out** | The timer is at 0, or it has this time left or less. |
| **The alarm was raised** | The alarm of the base started. You can set the number of seconds since then. |
| **A gate is open or closed** | The gate is open, or it is closed. A destroyed gate is open. |
| **All of these** | All of a list of conditions are true. Use it in **Any of these**. |

In a solo mission, **Units are near a place** also has **Count**. **Units that are awake** is the usual selection. To
include units that are asleep, destroyed or not in the battle, select **Units in any state**.

### Actions of an Event

| Action | Result |
|---|---|
| **Play the computer's voice** | The computer speaks one of its lines. |
| **Wake units** | The units get power. They must have the setting **Asleep until woken**. |
| **Show a place on the map** | The players see the area around a building or a position. In a solo mission, **To** can also be the enemy. |
| **Move an objective's marker** | The marker of the objective moves. |
| **Open or close gates** | The gates stay open or closed, or they move again. |
| **Bring in units** | The units come into the battle. They must have the setting **Out of play**. |
| **Damage buildings** | The buildings get damage, to this percentage. |
| **Destroy buildings** | This destroys the buildings, walls or bridges. |
| **Call an artillery strike** | An artillery strike hits the position after the usual warning. It is not from a team. |
| **Show a message** | A line of text shows in the chat. In a solo mission, it shows above the battle. |
| **Wait** | The actions after this one start later. |
| **Decide an objective** | The objective is a success or a failure. |
| **Change a building's side** | The buildings go to a different side. This is not a capture. |
| **Allow or refuse a capture** | Units can or cannot capture the buildings. |
| **Sound or stop the alarm** | The alarm of the base starts or stops. After a stop, **The alarm was raised** is still true, and its seconds continue from the first start. |
| **Make an earthquake** | An earthquake occurs around the position. It causes damage to buildings, and 'Mechs can fall. |
| **Set a train's speed** | The train runs at this speed. At the speed 0, it stops. Only a copy of a mission that has a train has this action. |

A solo mission also has these actions:

| Action | Result |
|---|---|
| **Turn a switch on or off** | A different event can wait for the [switch](#switches-counters-and-timers). |
| **Change a counter** | The counter gets a different number. |
| **Start a timer** | The timer starts at this time and goes down to 0. |
| **Turn buildings on or off** | A turret that is off does not fire. To stop the turrets of a generator, select the turrets, not the generator. |
| **Show or hide contacts** | The buildings are contacts on the map of the player, or they are not. |
| **Change a building's picture** | The building shows a different picture, such as a gun that goes up. |
| **Put salvage in a building** | The player gets these parts for the capture of the building or the vehicle. A vehicle with parts can always be captured. |
| **Give the player a strike** | The player gets more artillery strikes, sensor probes or camera drones. A player who has five or more of that type gets none. |
| **Play a sound** | The game plays one of its sounds. |
| **Close repair bays** | The units of the map do not go to these repair bays. The units of the player can still use them. |
| **End the mission** | The mission ends. The player wins or loses. |

Some actions have more settings in a solo mission:

- **Decide an objective**: **Voice and music** sets what the player hears. Select **The usual**, **None** or **By their
  numbers**.
- **Bring in units**: with **Asleep**, the units have no power until a different event wakes them.
- **Call an artillery strike**: **The enemy** can call the strike. It then falls only where a unit of the enemy sees the
  position. **Falls after** is the time to the strike: type 3 seconds or more, or type 0 for the usual time. With **Falls
  within**, the strike falls at a random position near the place.
- **Sound or stop the alarm**: the alarm can start without a sound.
- **Move an objective's marker**: the marker can move with a unit or a train.

An event can also give units new orders. The box shows this action, but you make it only in the [text
file](#events-in-the-file).

### Switches, Counters and Timers

These are for a solo mission. Use them when one event must know what a different event did.

| Name | Use |
|---|---|
| Switch | It is on or off. At the start of the mission, all switches are off. |
| Counter | It has a number. At the start of the mission, each counter is at 0. |
| Timer | It goes down to 0. A timer that did not start does not run out. |

You do not make them in a different box. When you type a new name in an action, the editor makes the switch, the counter
or the timer. Then you can select the name in the conditions of the other events.

In this example, the enemy sends units 30 seconds after the player captures two of three buildings:

1. Make three events. Each waits until the player captures one of the buildings. Then it adds 1 to the counter "captures".
2. Make the event "call for help". It waits until the counter "captures" has 2 or more. Then it starts the timer "help" at
   0:30.
3. Make the event "help comes". It waits until the timer "help" runs out. Then it brings in the units.

To make sure that the events are correct, use the [preview](#preview-in-redux-hd). The command [`--map
play`](#play-without-a-player) shows when each event occurred.

## Mission Settings

Click **Mission > Settings - Team 1** or **Mission > Settings - Team 2**. In a solo mission, click **Mission >
Settings**.

| Field | Match map | Solo mission |
|---|---|---|
| **Small Artillery** | 0 to 5 strikes | 0 to 5 strikes |
| **Large Artillery** | 0 to 5 strikes | 0 to 5 strikes |
| **Sensor Probes** | 0 to 5 probes | 0 to 5 probes |
| **Camera Drones** | Not available | 0 to 5 drones |
| **Resource Points** | 0 to 9,999,999 | 0 to 9,999,999 |
| **Drop Weight** | 5 to 1,200 tons | 5 to 1,200 tons |
| **Technology Base** | Not available | **IS** or **Clan** |
| **Time Limit (min)** | Refer to [Time Limit](#time-limit). | 0 for no limit, or 3 to 999 |
| **Player Briefing...** | Not available | The texts of the briefing |

A new mission has 100,000 resource points and a drop weight of 990 tons.

**Mission > Description** is the text of a match map. It can have 360 characters. In the [text
file](#the-text-file-of-a-mission), it can have 1,000.

### Time of Day

Click **Mission > Time of Day**. Then select **Day**, **Dusk** or **Night**. A new mission has **Day**.

| Time of day | How far units see, compared with the day |
|---|---|
| **Day** | 100% |
| **Dusk** | 80% |
| **Night** | 60% in the 1998 game. In Redux HD, 50% around the unit and 85% in the light of its headlight. |

These effects also occur at night in Redux HD:

- An enemy sees a unit with its headlight on from a distance of 85% also.
- To set the headlights of the selected units to on or off, the player pushes N.
- Sensors operate as they do in the day.

The preferences of a player change only the picture:

- If HD LIGHTING is on, dusk and night look darker.
- If HD LIGHTING is off, only a night looks darker.
- The values DUSK and NIGHT of HD LIGHTING always show that time.

The host of a match can select a different time of day for all players in MATCH OPTIONS.

### Weather

Click **Mission > Weather**. Then select the weather. A new mission has **Clear**.

In a match, the weather changes how the units fight:

| Weather | Flames burn | Fire spreads | Hits at long range | Sight | Falls of 'Mechs | Vehicle speed |
|---|---|---|---|---|---|---|
| **Clear** | 100% | 10% | No change | 100% | No change | 100% |
| **Rain** | 60% | 5% | No change | 100% | +5 points | 95% |
| **Downpour** | 30% | 2% | -5 points | 80% | +10 points | 90% |
| **Light Snow** | 80% | 8% | No change | 100% | +5 points | 95% |
| **Snow** | 60% | 5% | No change | 90% | +10 points | 85% |
| **Blizzard** | 40% | 3% | -5 points | 70% | +15 points | 75% |

- "Flames burn" is the part of the usual time that a fire continues.
- "Fire spreads" is the chance that a fire starts on a thing that it touches.
- "Hits at long range" is the change in the chance to hit, in points of 100.
- "Sight" is how far units see. At dusk and at night, the decrease for the time of day also applies.
- "Falls of 'Mechs" is the change in the chance that a 'Mech falls after a hit or a jump, in points of 100.

In a solo mission, the weather changes only the picture. In a match, the game of each player must have this function. If
one game does not have it, the weather does not change the fight.

If WEATHER is on in the preferences of a player, the game shows the rain or the snow. The other values of WEATHER, such
as RAIN, always show that weather. They change only the picture.

The host of a match can select different weather for all players in MATCH OPTIONS.

### Time Limit

For a match map:

1. Click **Mission > Time Limit...**.
2. Type the number of minutes. Type 0 for no limit, or 3 or more.
3. Click **OK**.

For a solo mission, use **Time Limit (min)** in **Mission > Settings**.

### Match Options

**Mission > Match Options...** sets the first value of the options that the host sees in MATCH OPTIONS. The host can
change each value.

| Column | Options | Values |
|---|---|---|
| **Match** | **ARTILLERY**, **PROBES**, **SENSORS**, **MINES** | **HOST'S CHOICE**, **ON**, **OFF** |
| **Match** | **MOST SKILLED PILOT** | **HOST'S CHOICE**, **ELITE**, **VETERAN**, **REGULAR**, **GREEN** |
| **Weapons** | Each group of weapons, such as **LRMS** or **LASERS** | **HOST'S CHOICE**, **ON**, **OFF** |

If you select **HOST'S CHOICE**, the map sets no value for that option.

## The Force and the Shop

In a solo mission, you can give the player units, pilots and parts. You can also set what the player can buy. A match
map does not have these functions.

If you give the player no units, the player must buy them before the battle.

To set the force of the player:

![The Starting Force box. The player starts with three units.](docs/editor/starting-force.png)

1. Click **Mission > Starting Force...**.
2. In **Search**, type a part of a name.
3. Select a line below it. Then click **Add**.
4. Below **Player starts with**, select the new line.
5. Type the **Number**.
6. To change the weapons of a unit, click **Equipment...**. Refer to [Equipment](#equipment).
7. Click **OK**.

A force can have a maximum of 50 units, and 1,000 parts of one type. There are 30 pilots, and a force can have each of
them one time.

To set the shop:

1. Click **Mission > Shop...**.
2. In **Starts with**, select **Inner Sphere**, **Clan** or **Nothing**.
3. Select the lines to change.
4. Below the list, select **None**, **No limit** or **Number**.
5. For **Number**, type how many the player can buy.
6. Click **OK**.

A new mission starts with the shop of its **Technology Base**. The column **Changed from** shows the value of the usual
shop. To see only the lines that you changed, select **Only changed**. The shop does not sell a pilot that the player
has.

## Selection, Copies and Undo

### Select

| To select this | Do this |
|---|---|
| One thing | With the **Select** tool, click it. |
| One tile | With the **Select** tool, click the ground. |
| More things | Hold Shift or Ctrl and click each thing. |
| All the things in an area | With the **Select Area** tool, drag a rectangle. |
| All the map | Push Ctrl+A. |

To cancel the selection, push Esc.

To move a thing, drag it with the **Select** tool. Its links, orders and objectives stay with it.

### Copy and Paste

You can copy a part of a map with its ground, walls, roads, forest, buildings and units.

![A copy below the pointer. The parts that fit are green and the other parts are red.](docs/editor/paste.png)

1. Select the things to copy. To copy the ground also, use **Select Area**.
2. Push Ctrl+C.
3. Push Ctrl+V. The copy moves with the pointer.
4. Move the copy to a position where all of it is green.
5. Click the map. To cancel, push Esc.

If you click when a part is red, the editor shows a message that gives the cause.

| Command | Function |
|---|---|
| **Cut** (Ctrl+X) | Copies the things and removes them. The ground stays. |
| **Paste** (Ctrl+V) | Puts the copy on the map with its ground. |
| **Paste Without Ground** (Ctrl+Shift+V) | Puts only the things on the map. The ground there does not change. |
| **Duplicate** (Ctrl+D) | Copies the selected things. The copy then moves with the pointer. |

The editor adjusts the ground around the copy. You can open a different map and paste the copy there. The editor keeps
the copy until you close the editor.

A copied unit keeps its settings. If you also copied the target of its order, the order of the new unit is about the new
target. If you did not, the order stays about the old target. If the old target is not on the map, the new unit gets the
order **Attack**, and the editor shows a message.

### Undo

Push Ctrl+Z to undo the last step. Push Ctrl+Y to do the step again. One undo cancels all of one brush stroke, one cut
or one paste. You can also undo steps from before the last save.

If you undo a removal, the editor also adds the links, orders and objectives again.

You cannot undo changes to the objectives or to the settings of the mission.

## Search and Find

**To find a piece in Map Features:**

1. Push Ctrl+Shift+F.
2. Type a part of the name, such as "hangar".
3. Push the arrow keys to select a picture.
4. Push Enter. You can then put the piece on the map.

To clear the search box, push Esc.

**To find a thing on the map:**

1. Push Ctrl+F.
2. Type a part of the name, such as "turret" or "Team 1".
3. Push Enter to go to the next result. Push Shift+Enter to go to the result before it.
4. Push Esc to close the bar.

You can also type the name that the [text file](#the-text-file-of-a-mission) gives to a building or a unit.

The bar shows the number of results. Orange corners show the current result. Light blue corners show the other results.
**Find...** finds buildings, units, drop zones, walls and bridges.

## The Problems Pane

The **Problems** pane shows what is wrong with the map during your work. To open it, click **View > Problems**.

| Symbol | Result |
|---|---|
| Red cross | You cannot save the mission until you repair the problem. |
| Yellow triangle | You can save the mission, but a part of it can operate incorrectly. |

Click a problem to select its cause on the map.

| Problem | Solution |
|---|---|
| "This mission needs at least one drop zone." | Add a [drop zone](#drop-zones). |
| "This mission needs at least one unit." | Add a [unit](#units). |
| "This mission needs at least one objective." | Set an [objective](#objectives). |
| "Each team needs 3 drop zones..." | Make sure that each team has 3 drop zones. |
| "Team 1 has no objective." | Set an objective for Team 1. |
| "This map has...computer units; a match holds 232." | Remove units until the map has 232. A solo mission has the same limit. |
| "This map has too many objects for the original game." | Remove some things. Refer to [Limits and Compatibility](#limits-and-compatibility). |
| "A Turret Control isn't linked to a turret." | [Link](#links) the control. If it has no function, remove it. |
| "...is no longer on the map." | Give the unit a new [target](#orders). |
| "...has no target." | Give the unit a target. As an alternative, change its order. |
| "...goes for repairs, but its side has no..." | Put that repair bay on the map. Then give it the side of the unit. As an alternative, remove the number from [Goes for repairs at (%)](#repairs). |
| "...runs the script..., which isn't in Data\Missions\Warriors." | Put the file of the script in that folder. As an alternative, remove the name from **Own script**. Refer to [A Script for a Unit](#a-script-for-a-unit). |
| "...runs the script.... A script's name can have only..." | Change the name of the file. Then change the name in **Own script**. |
| "The script...has a mistake on line..." | Correct that line of the file. Refer to [Find a Mistake in a Script](#find-a-mistake-in-a-script). |
| "...can be only in a solo mission." | Delete the unit. |
| "...joins the player, so it does not follow the orders that you gave it." | Remove the orders of the unit, and its orders in the [events](#events-in-the-file). The player commands it. |
| "...joins the player, so it does not run the script..." | Remove the name from **Own script**. The player commands the unit. |
| "...is where it can't move." | Move the unit to ground that units can enter, or to a cell beside that ground. Two cells are not beside each other if they touch only at a corner. |
| "Move the...drop zone at..., or change the direction of its square..." | Move the [drop zone](#drop-zones) away from walls, water and buildings. As an alternative, change its **Direction of the Square**. |
| "The path of...has a point at..., where units can't go." | Give the unit a new [path](#orders). |
| "In the event "Reinforce", the path of...has a point at..., where units can't go." | Give the orders of that [event](#events) a new path. |
| "...is past the map's edge, where no player sees it." | Change the position in the [event](#events). |
| "This map has...objectives; a match holds 8." | Remove objectives until the two teams have 8 together. |
| "...has no primary objective, so..." | Set the option **Primary** of one of the [objectives](#objectives) of that team or mission. |
| "This mission has a guard objective but no time limit. It may never end." | Set a [time limit](#time-limit). |
| "The time limit of...is longer than the mission's." | Decrease the time limit of the [objective](#objectives). |
| "...guards only the first of its units. Give it a number." | Click **More...**. Then type the **Number** of units to guard. |
| "...is about 3 units, and the map has 2." | Decrease the number of the objective. As an alternative, add units. |
| "NAME.mission.json, line 12:..." | Correct that line of the [text file](#mistakes-in-the-file). The map does not show the mission of the file until then. |
| A note about the files of a map of the game | Refer to [Change One of the Maps of the Game](#change-one-of-the-maps-of-the-game). |

A new map has no mission, and the pane shows that. The map has a mission after you add a unit, a drop zone, a link or an
event, or change an objective. A map that has a [text file](#the-text-file-of-a-mission) also has a mission, such as a map
from the [map command](#the-map-command). Without a mission, you can use **Save Map Only**.

## Save and Recover

### Open a Map

![The Open Map box. The search found the map "brokenx".](docs/editor/open-map.png)

1. Click **File > Open...** (Ctrl+O).
2. To find a map, type a part of its name in **Search**.
3. Select the map. The picture shows it.
4. Click **Open**.

The list has your maps first, and then the other maps. Each line shows the name of the map, its type, and "Yours",
"Added" or "The game's". The type is "Match", "Solo mission" or "Ground only". The size of the map is below its picture.

"Added" is a map from the folder `Maps` ([Add a Map to Your Game](#add-a-map-to-your-game)). You can open it with its
mission. When you save it, the editor asks you for a new name, and the map in `Maps` does not change.

The maps of the game have the names that the game shows in its list of maps. If two maps have the same name, the list
also shows the names of their files. If one of your missions uses the ground of another map, the list shows the name of
the mission, and then the name of the ground.

The missions of the campaigns have the names that the game shows, such as "Campaign 1-1: Liberate work camps". They open
with their units and objectives, as do the solo missions of the game. Refer to [Change One of the Maps of the
Game](#change-one-of-the-maps-of-the-game). When you save one, the editor asks you for a new name.

A map that is "Ground only" has no mission. You get the ground, the buildings, the roads and the trees. Use one as the
start of a new map.

You can also open a map that a person made in the 1998 editor. Its files are an `.fst` file, and an `.sol` file for a solo
mission or an `.mpk` file for a match:

1. Put the `.fst` file in the game folder.
2. Put the `.sol` or `.mpk` file in `Data\Savegame`.
3. Start the editor. The map is in the list.

**File > Open Recent** shows the last 4 maps that you used. On Windows, a map of another copy of the game is gray.

You can also search for the name of a file. To find the first mission of the campaign, type "mis0101" in **Search**. To
find the largest maps, type a size, "240" or "180".

**Open its mission too** opens the units, the drop zones, the objectives and the settings. If you clear it, you get only
the ground and the buildings. When you save them, the editor asks you for a new name. If this option is gray, the
editor cannot open the mission.

You can open match maps and solo missions in the two editors. The editor changes to the correct one.

To delete a map:

> **CAUTION:** Make sure that you do not use the map again. The editor removes all its files. You cannot undo this
> step.

1. Click **File > Open...**.
2. Select one of your maps.
3. Click **Delete**.
4. Click **Yes**.

If the editor cannot remove a file of the map, it shows the name of the file and keeps the full map. The map stays in the
list. Make sure that the file is not read-only and that no other program uses it. Then delete the map again.

### Save

1. Click **File > Save...** (Ctrl+S).
2. If the map is new, type a **Map Name**. Then click **OK**.

A name must obey these rules:

- It has 1 to 16 characters.
- It contains only letters, numbers and underscores.
- It starts with a letter.
- It does not start with "campaign".
- It is not the name of a map of the game.
- It is not the name of one of your [campaigns](#make-a-campaign).

| Command | Function |
|---|---|
| **Save...** | Saves the map and its mission. |
| **Save As...** | Saves them with a new name. |
| **Save Map Only** | Saves the ground and the buildings, but not the mission. It does not examine the mission. Use **Save...** before you give the map to other players. |

**Save...** and **Save As...** also write the mission as [text](#the-text-file-of-a-mission).

If **Save As...** replaces a map of the other type, the editor removes the files of the old type. For example, if a match map
replaces a solo mission, it is only in the list of match maps.

The status bar shows "Saved" and the name. The editor then makes the pictures of the map for the briefing. You can
continue your work during this time.

### Recover a Map

The editor makes a recovery copy of a changed mission every 2 minutes. If the editor stops before you save, the next
start shows a question about the copy.

- To open the copy, click **Yes**. Then save it.
- To remove the copy, click **No**.

If another program changed the files of the map after the editor made the copy, the editor asks you a question. **Yes**
opens the files, and you lose the copy. **No** keeps the copy. Your next save then replaces the files.

If the editor stops during a save, the files of the map can be incomplete. The next start restores the files from before
the save, and a message tells you this. A recovery copy can have your last changes.

## Preview in Redux HD

The preview shows a match map in the game. It is not available for a solo mission.

1. Click **Mission > Preview in Redux HD**. The editor saves the map and starts the game.
2. Examine the map. You can move the view and zoom.
3. Click RESUME to start the battle. The computer units then obey their orders.
4. Click ABORT MISSION to close the game.

On Windows, the game file `MCRedux.exe` must be in the same folder as `MCEditor.exe`. On a Mac, the editor starts the game
that it came with.

## Give a Map to Other Players

Each player in a match must have the same files of the map. The editor puts all of them in one file, a map package
(`NAME.mcgmap`), which you send to the other players.

1. Click **File > Write Distribution File...**. The editor saves the map first.
2. Select a folder and a name.
3. Type your name in **Made by**. If more persons made the map, put commas between the names.
4. Examine **Version**. The first package is version 1. After that, the box shows the next number.
5. Click **Save**. The editor plays a sound when the file is ready.

The editor keeps your name and the version with the map. A copy of the map (**Save As**) is a different map and starts
again at version 1.

The package contains the ground, the pictures, the mission and its text, the shop, and the
[equipment](#equipment) of units that have **Custom**. It contains no file of the game, and nothing about your computer.

### Add a Map to Your Game

1. Open the folder of the game. On Windows, right-click the shortcut. Then click **Open file location**. On a Mac, it is
   `MechCommander Redux HD` in the Applications folder.
2. Put the package in the folder `Maps`.
3. If the game is on, close it.
4. Start the game.

A match map is in **CHOOSE MAP**. A solo mission is in **SOLO MISSIONS**, below **YOUR MISSIONS**.

To remove the map, take the package out of `Maps`. The game changes no other file.

- **A new version**: put it in `Maps`. The game uses the highest version. You can delete the old package.
- **You have the files of the map already**, in the folder of the game or in the saves folder: if they are the same,
  there is no problem. If they are different, the game uses your files and ignores the package.
- **The map is not in the list**: two maps cannot have the same file name. Also, the game ignores a package with damage. The
  command `--map list` shows the cause. The log of the game also shows it.

You can also do this with [the map command](#the-map-command):

| Command | Result |
|---|---|
| `--map pack NAME --author "your name"` | Writes `NAME.mcgmap` in the current folder. The author is necessary the first time only. `--version 1.2` sets the version. `--out FILE.mcgmap` sets the file. |
| `--map add FILE` | Puts a package in `Maps`. If the map is there, it replaces it with the newer version. |
| `--map list` | Shows the maps in `Maps`, and the cause if the game ignores one. |
| `--map remove NAME` | Removes the map from `Maps`. |

`pack` uses the files that `--map build NAME` writes. Do that command first.

A mod is a different thing: it changes the weapons, the units or the pictures of the game. Refer to the [guide to
mods](MODS.md).

An older editor wrote the folder of your computer in the files of a map. If `pack` tells you this, save the map again in
the editor. As an alternative, do `--map build NAME`.

### Players of the Original Game

The original game cannot open a `.mcgmap` file. For its players, select **MCX Distribution Files, for the original game
(*.dpk)** in the list of file types. They open the `.dpk` file with `MCXTRACT.EXE` from the original game.

Redux HD also opens `.dpk` files. Put them in `Maps`. The editor shows them in the **Open Map** box as **Added**, and opens
them with their missions.

## Make a Campaign

A campaign is a sequence of your solo missions. The player goes from one mission to the next with the same units, pilots
and resource points. You put the missions in their sequence in the **Campaign** box. Then the editor makes one package
of the campaign, which you send to other players.

1. Make each [solo mission](#make-a-solo-mission). Save it.
2. Click **File > Campaign...**. When the editor starts, you can also click **Campaign Editor**. A map does not have to
   be open.
3. Type the **Name** of the campaign. If you want, type a **Summary** of one or two sentences. The page of the campaign
   in **CAMPAIGNS** shows it.
4. Select a mission in **Not in this campaign**. Then click **Add**. You can also double-click the mission. It goes to
   **In this campaign**.
5. Put the missions in their sequence with **Up** and **Down**. **Remove** takes a mission out of the campaign. It does
   not delete the mission.
6. Read the list at the bottom of the box. Correct each line that has a red cross.
7. Click **Save**.
8. Click **Write Distribution File...**. Type your name in **Made by**, and examine **Version**.
9. Select a folder and a name. The editor builds the missions that are not up to date. Then it writes the package,
   `NAME.mcgmap`.

To play the campaign, put the package in the folder `Maps`, as you [add a map](#add-a-map-to-your-game). The campaign is
in **CAMPAIGNS**, below the other campaigns. The player can save, load and continue it as the campaigns of the game.

If you take the package out of `Maps`, the campaign is not in **CAMPAIGNS** after the next start. The game keeps the
saves. If you put the package in again, the player can continue.

To change a campaign, click **Open...** in the box. To start a different one, click **New**.

To change a mission of the campaign, double-click it in **In this campaign**, or click **Open Mission**. The box closes,
and the editor opens the mission. After you save the mission, click **File > Campaign...** again. The box shows the same
campaign.

### Operations

The game puts the missions of a campaign in groups, the *operations*. A new campaign has one. To make more:

1. Select the last mission of the first operation.
2. Click **New Operation**. The missions after it are now in the new operation. If there are none, the new operation is
   empty, and **Add** puts missions in it.
3. If you want, type an **Operation name**. Without a name, the operation has only its number.

**Up** and **Down** also move a mission into a different operation. If you select an operation, they move it with all
its missions. **Remove** takes out only the operation. Its missions stay in the campaign.

### What the Box Shows You

A red cross is a mistake. The editor cannot write the package until you correct it. A yellow triangle is a warning.
Click a line to select its mission.

| The box shows | Do this |
|---|---|
| A mission is not there | Remove it, or make a solo mission with this name. |
| A mission is a match map | Remove it. A campaign can have only solo missions. |
| A mission is not your own | Open it, save it with a new name, and use that mission. |
| A mission has a name that is not permitted | Open it, and save it with a new name. The name cannot start with "campaign". |
| A mission has mistakes | Open it and correct the mistakes in [the Problems pane](#the-problems-pane). |
| The game does not use a force and a shop (warning) | Nothing, if you agree. See [What the Player Has](#what-the-player-has). |
| The **Drop Weight** is 990 tons (warning) | Open the mission, and set it in **Mission > Settings**. |

### What the Player Has

The first mission gives the units, the pilots, the parts, the shop, the resource points and the technology base. The
game ignores these settings in the other missions. The box shows you which missions have a force or a shop that the
game does not use.

- The player keeps the units and the pilots that remain after each mission.
- The [reward](#objectives) of each objective increases the resource points.
- The drop weight that the player does not use also increases the resource points, by 200 for each ton. The
  990 tons of a new mission give too many. As a result, you must set the **Drop Weight** of each mission. The box
  shows you which missions have the 990 tons.
- The shop has the same things for all of the campaign. A mission does not add to it.
- The music and the speed on roads agree with the ground of the first mission, Port Arthur or Cermak. In a new version of
  the campaign, they do not change. This is also true if the first mission has the other ground.
- After the last mission, the game goes to the main menu.

### The Text File of a Campaign

The editor keeps the campaign in a text file, `Data\Missions\NAME.campaign.json` in the game folder. You can also write
this file yourself, with a text editor such as Notepad. Then [the map command](#the-map-command) examines and packs the
campaign. The box and the command use the same file: you can start with one and continue with the other.

1. Write the name of the campaign, and the file names of the missions in their sequence:

   ```json
   { "format": 1, "name": "Frontier", "missions": ["patrol", "river"] }
   ```

2. Save the text as `Data\Missions\NAME.campaign.json`. For example, `frontier.campaign.json`.
3. Do the command `--map campaign NAME --build`. It writes the files of the missions that are not up to date. Then it
   examines the campaign.
4. Repair the mistakes that the command shows. Then do the command again.
5. Do the command `--map pack NAME --author "your name"`. It writes `NAME.mcgmap` in the current folder.

When you save in the box, your comments and the layout of the file stay. If a save would remove a comment, for example
the comment of a mission that you removed, the editor asks you first. If the file has a mistake that the box cannot show,
the box does not open it, and shows you the line. If a different program changed the file while it was open in the box, the
editor asks you before it replaces the file. It also asks you before it writes the package.

To make an operation, put its missions in square brackets:

```json
{
  "format": 1,
  "name": "Frontier",
  "summary": "Three days on the border, with one company.",
  "missions": ["patrol", "river", ["relief", "convoy"]],
  "operations": ["Border", "Relief"]
}
```

This campaign has two operations. "Border" has the missions `patrol` and `river`. "Relief" has `relief` and `convoy`.

| Part | Contents |
|---|---|
| `"format"` | Always 1 |
| `"name"` | The name in **CAMPAIGNS**, with a maximum of 40 characters. The game cannot have a campaign with the same name. |
| `"summary"` | One or two sentences for the page of the campaign, with a maximum of 300 characters. You can omit it. |
| `"missions"` | The file names of 1 to 100 of your solo missions. A mission can be in the campaign only one time. |
| `"operations"` | The names of the operations, with a maximum of 40 characters each. You can omit it. Then an operation has only its number. |

### Mistakes in the File of a Campaign

The command shows each mistake with its line:

```
frontier: 2 mistakes.
  frontier.campaign.json, line 5: There is no map called rivr; did you mean river?
  frontier.campaign.json, line 6: yard is a match map, and a campaign has single-player missions
```

A campaign and a map cannot have the same file name.

## Limits and Compatibility

| Item | Match map | Solo mission |
|---|---|---|
| Computer units | 232 | 232 |
| Turrets | 65,536 | 65,536 |
| Drop zones | 3 for each team | 3 |
| Objectives | 8 for the two teams together | 8 |
| Orders of one unit | 16 | 16 |
| Units in **Starting Force** | Not available | 50 |

A match can have 256 units. The 24 units of the players are part of this number.

To join a match on the map, the game of each player must have some functions. The status bar shows them:

| Status bar | Cause |
|---|---|
| "ANY GAME" | The map has only what the 1998 game has. All players can join. |
| "REDUX HD: TURRETS" | The map has more than 64 turrets, or a building of the third side. |
| "REDUX HD: UNITS" | The map has computer units, or the third side has buildings and is an ally of a team. |
| "REDUX HD: WEATHER" | The weather is not **Clear**. |
| "REDUX HD: NIGHT" | The time of day is **Night**. |
| "REDUX HD: DISASTERS" | An [event](#events-in-the-file) of the map has an artillery strike or an earthquake. |

The status bar can show more than one function, such as "REDUX HD: TURRETS, UNITS".

If the status bar shows "ANY GAME", the map must also be small enough for the 1998 game. If it is not, the [Problems
pane](#the-problems-pane) shows that the map has too many objects. A map for Redux HD does not have this limit.

## Change One of the Maps of the Game

You can open a match map, a solo mission or a mission of the campaigns with its units and objectives. You then save it with
a new name. The map of the game stays as it is.

1. Start the editor.
2. Click **Multiplayer Mission Editor** for a match map, or **Solo Mission Editor** for the others.
3. Click **Edit Mission**.
4. Select the map. Then click **Open**.
5. Read the notes in the [Problems pane](#the-problems-pane).
6. Change the map.
7. Click **File > Save As...**.
8. Type a new name. The editor does not accept the names of the maps of the game.
9. Click **OK**.

The editor reads the mission from the files that the game uses. Each note tells you one difference between the map of the
game and your copy. The same notes are at the top of the [text file](#the-text-file-of-a-mission) of your copy. If the
editor cannot read all of the script, a message tells you when you open the map.

A person wrote lines in the script of some maps:

- In a match map, these lines are not in your copy.
- In a solo mission or a mission of a campaign, your copy keeps the lines that it can. Refer to [the next
  part](#a-solo-mission-or-a-mission-of-a-campaign).

An added map can have a unit, a pilot or a script of a unit with a file that only its package contains. A save puts a copy
of this file in the game folder, with the files that the script includes. Your copy of the map then operates without the
package. If [your part of the script](#your-part-of-the-script-of-a-mission) includes such a file, you must put it in the
folder. The file stays when you delete your map. If a new
version of the added map has a different file with the same name, the game does not use the new version. The command
`--map list` then shows the name of the file. Delete this file from the game folder.

> **CAUTION:** Examine the objectives before you save. For 31 of the match maps, a person wrote the script. These maps
> open without their objectives, and the notes tell you which objectives are not there.

### A Solo Mission or a Mission of a Campaign

A person wrote parts of the script of most of these missions. In your copy, these parts are [events](#events) that you can
change. Their names tell you what they do, such as "Mission start", "HQ captured", "Objective 1 done", "Look-out 1" and
"Arrival 1". Many of them use [switches, counters and timers](#switches-counters-and-timers) with the names from the script.

If the editor cannot make events from the script of a mission, your copy keeps these parts in the file
`Data\Missions\NAME_OWN.abi`. NAME is the name of your map. Only two of the missions that come with the game need this
file: `Op_Excalibur_p1` ("PRISON BREAK") and `P_S_BANAWE_v1` ("*EMERGENCY*"). You can change it in a text editor. Refer to
[Your Part of the Script of a Mission](#your-part-of-the-script-of-a-mission).

The events can occur a moment before or after the same part of the original script. If your copy does not have a part, or if
a part can operate differently, a note tells you. Read the notes. Then [play the map](#play-without-a-player).

- If the mission has its own file `_OWN.abi`, your copy keeps that file as it is.
- If a unit comes in at a set time, **Comes in at** in the settings of the unit has the time.
- The marker of an objective can be away from its first target. In your copy, the event "Markers" moves it there.
- The editor shows an objective that the script decides in its own way as **Decided by Events**. The events with the number
  of the objective in their names make it a success or a failure. If the file decides the objective, the list of objectives
  shows "Own Script".
- The file finds a unit by its group, and a building by its number. If you add or remove a building, some of these numbers
  can change. If you remove a unit, the file does not find it. Then examine the file.
- Trains stay in your copy, but the map does not show them. To run or stop a train, use an
  [event](#actions-of-an-event). If the editor does not have the type of the first car of a train, or if this car does not
  point along its track, the train is not in your copy.
- In a campaign, a unit can be between two cells, or on one cell with other units. The map shows it on the nearest empty
  cell. In your copy, the unit starts at its initial position until you move it.
- The units of your copy use the same routes as the original until you change the ground.
- In some missions, a drop zone takes less than four units, or its units do not make a square. In your copy, they are the
  same. To change them, refer to [Drop Zones in the File](#drop-zones-in-the-file).
- The map shows each building and each tree in the middle of a cell. In your copy, it stays at its initial position until
  you move it or change the height of the ground below it.
- A unit with the order **Destroy Unit** goes to its target, but attacks each enemy that it meets. To make it prefer its
  target, set `"any enemy"` to `false` in the text file.
- In a campaign, the player brings units and resource points from the mission before. Your copy has no units for the
  player, and has the standard resource points. To give the player units, click **Mission > Starting Force**. To change
  the resource points, click **Mission > Settings**.
- Your copy of a solo mission has the same [force and shop](#the-force-and-the-shop). A unit that is
  damaged at the start is not damaged in your copy. If the editor does not know a pilot or a part, your copy does not
  have it. A note tells you of each of these.

To use only the ground, clear **Open its mission too** in the **Open Map** box.

## The Text File of a Mission

Each save writes the mission as text in `Data\Missions\NAME.mission.json`. The editor reads this file when you open the
map. With this file, you can change a mission in a text editor. An AI assistant can also write the file. To let it do
this, give this guide to the assistant. Then tell it what the mission must have.

The file contains the units, the drop zones, the objectives and the settings. It does not contain the ground, the walls
and the trees. The file gives a name and a function to a building, but the building must be on the map before that.

The game does not read this file. After each change, save the map in the editor. As an alternative, use the
[command](#the-map-command) **build**.

Keep this file. The files that the game reads do not have all of its contents, such as the orders that the editor writes
in `NAMEOrders.abl`. If you open and save a mission without its text file, the editor keeps that script as
`NAMEOrders.abl.bak`.

### Change the File

1. Save the map in the editor.
2. Open `Data\Missions\NAME.mission.json` with a text editor, such as Notepad.
3. Change the text.
4. Save the file.
5. Look at the map and at the **Problems** pane in the editor.
6. If there are no mistakes, click **File > Save...** in the editor.

The map can stay open in the editor when you change the file. The editor reads the file again after each change, and the
status bar tells you.

If the map also has changes that you did not save, the editor asks you a question. **Yes** reads the file, and you lose
your changes on the map. **No** keeps your changes on the map. Your next save then replaces the text.

A save also asks you a question if another program changed the text or the map, and the editor did not read the change.
**Yes** replaces the change with your map. **No** stops the save.

A save in the editor keeps your comments and the layout of your text.

### Mistakes in the File

If the text has a mistake, the map does not change. The **Problems** pane shows each mistake with a red cross. It gives
the line and the cause. These are two examples:

```
cross.mission.json, line 25: west turret: no "Laser Turret" stands at [157, 180]; the nearest is at [157, 172]
cross.mission.json, line 33: units, tank: "facing" can't be "southwset"; did you mean "southwest"?
```

Correct the text. Then save the file again. If you save the map before that, the editor asks you a question. **Yes**
then replaces the text with the mission that the map shows.

### An Example

This is the full mission of a match map with the name `cross`. The map has 120 × 120 tiles, a headquarters, a turret
control and two turrets. You can make this map with the [map command](#commands-for-a-full-map).

```json
{
  "format": 1,
  "kind": "match",
  "title": "The Crossroads",
  "description": "A garrison holds the headquarters between the two teams.",
  "time of day": "dusk",
  "weather": "rain",
  "time limit": 30,
  "teams": {
    "team 1": { "resource points": 120000, "drop weight": 400 },
    "team 2": { "resource points": 120000, "drop weight": 400 }
  },
  "third side": { "name": "Garrison", "fights": "both teams" },
  "drop zones": {
    "team 1": [[45, 165], [45, 180], [45, 195]],
    "team 2": [[315, 165], [315, 180], [315, 195]]
  },
  // These buildings are on the map. The text gives them a name and a part in the mission.
  "buildings": {
    "headquarters": { "type": "Headquarters Building", "at": [180, 180] },
    "control": {
      "type": "Turret Control", "at": [190, 169], "side": "third side",
      "controls": ["west turret", "east turret"]
    },
    "west turret": { "type": "Laser Turret", "at": [157, 172] },
    "east turret": { "type": "Laser Turret", "at": [202, 172] }
  },
  "units": {
    "guard": {
      "type": "Mad Cat A", "at": [156, 156], "side": "third side", "pilot": "veteran",
      "orders": { "do": "patrol loop", "path": [[204, 156], [204, 204], [156, 204], [156, 156]] }
    },
    "tank": { "type": "Manticore", "at": [180, 204], "side": "third side", "facing": "southwest" }
  },
  "objectives": {
    "team 1": [
      { "do": "capture buildings", "targets": ["headquarters"], "description": "Capture the headquarters" }
    ],
    "team 2": [
      { "do": "capture buildings", "targets": ["headquarters"], "description": "Capture the headquarters" }
    ]
  }
}
```

### The Format

- The file is JSON. Put each name and each text in quotation marks. Put a list in `[ ]`. Put a group of parts in `{ }`.
- Each file must have `"format"` and `"kind"`. The other parts are optional. If a part is not there, it has its start
  value.
- A comment starts with `//` and stops at the end of the line. It can also be between `/*` and `*/`.
- A comma after the last value is not a mistake.
- Write the names of the parts exactly as this guide shows them. A part that the editor does not know is a mistake.
- Give a different name to each building and each unit. A name can have 40 characters.

### Positions on the Map

A position is `[column, row]`, such as `[180, 164]`. It is one cell, and a tile has 3 × 3 cells. The status bar of the
editor shows the numbers of the cell below the pointer.

| Size of the map | Columns and rows | Center | Maximum sum |
|---|---|---|---|
| 120 tiles | 0 to 356 | `[178, 178]` | 170 |
| 180 tiles | 0 to 536 | `[268, 268]` | 260 |
| 240 tiles | 0 to 716 | `[358, 358]` | 350 |

- `[0, 0]` is the top corner of the map in the editor. The column increases to the bottom right. The row increases to
  the bottom left.
- For a line from left to right on the screen of the player, increase the column and decrease the row by the same number.
  For a line from top to bottom, increase the two.
- In a picture that the [map command](#the-map-command) makes, `[0, 0]` is at the top left.
- One cell is approximately 8.5 m on each side, and one tile is approximately 26 m.

Units cannot go into the four corners of the grid. The ground where they can go is a diamond. To make sure that a unit
or a drop zone is in it:

1. Find how many columns the position is from the center.
2. Find how many rows it is from the center.
3. Add the two numbers. The sum must not be more than the maximum sum in the table.
4. Make sure that the position is 33 cells or more from each edge of the map.

### The Parts of the File

| Part | Value | Start value |
|---|---|---|
| `"format"` | `1` | You must write it. |
| `"kind"` | `"match"` or `"solo"` | You must write it. |
| `"title"` | The name of the mission, with a maximum of 128 characters | Empty |
| `"description"` | The text for the players of a match map, with a maximum of 1,000 characters | Empty |
| `"time of day"` | `"day"`, `"dusk"` or `"night"` | `"day"` |
| `"weather"` | `"clear"`, `"rain"`, `"downpour"`, `"light snow"`, `"snow"` or `"blizzard"` | `"clear"` |
| `"time limit"` | The minutes, from 3 to 999, or minutes and seconds such as `"12:30"`. 0 is no limit. | `0` |
| `"music track"` | The number of the music, from 1 to 5 | `0`, the first music |
| `"teams"` | The supplies and the briefing of `"team 1"` and `"team 2"`. Only a match map has it. | Refer to the table below. |
| `"third side"` | The `"name"`, and what it `"fights"`: `"both teams"`, `"alongside team 1"` or `"alongside team 2"`. Only a match map has it. | `"Renegades"`, `"both teams"` |
| `"match options"` | The [options](#match-options) that the map sets. Only a match map has it. | The host selects them. |
| `"drop zones"` | For a match map, 3 positions for `"team 1"` and 3 for `"team 2"`. For a solo mission, a list of 1 to 3 positions. Refer to [Drop Zones in the File](#drop-zones-in-the-file). | None |
| `"buildings"` | Refer to [Buildings in the File](#buildings-in-the-file). | None |
| `"units"` | Refer to [Units in the File](#units-in-the-file). | None |
| `"objectives"` | For a match map, a list for `"team 1"` and a list for `"team 2"`. For a solo mission, one list. Refer to [Objectives in the File](#objectives-in-the-file). | None |
| `"markers"` | A list of the positions of each **Extraction Marker** that no objective uses | None |
| `"train cars"` | The cars of a train, for a copy of a mission of the game. Each has its `"file"`, its `"train"` from 1 to 4, `"x"` and `"y"` from the middle of the map, and its `"rotation"` in degrees. The files are `"engine"`, `"trainone"`, `"traintwo"`, `"trainthr"`, `"trainfor"`, `"trainfiv"` and `"trainsix"`. The first train has the number 1, and no number is left out. The first car of a train points along the track: its `"rotation"` is 45, -45, 135 or -135. Only a solo mission has it. | None |

A solo mission also has the parts in [Solo Missions in the File](#solo-missions-in-the-file).

You can save a match map only if each team has 3 drop zones and an objective. You can save a solo mission only if it has
a drop zone, a unit and an objective.

Each team in `"teams"` can have these parts:

| Part | Value | Start value |
|---|---|---|
| `"resource points"` | 0 to 9,999,999. Write the number without commas. | `100000` |
| `"drop weight"` | 5 to 1,200 tons | `990` |
| `"small artillery"`, `"large artillery"`, `"sensor probes"` | 0 to 5 | `0` |
| `"briefing"` | The texts `"objectives"`, `"description"`, `"tactical warnings"` and `"tactical notices"`. Team 2 can also have a `"title"`. | Empty |

The parts of `"match options"` have the value `"on"` or `"off"`. They are `"artillery"`, `"probes"`, `"sensors"`,
`"mines"`, `"lrms"`, `"srms"`, `"thunderbolts"`, `"ppcs"`, `"lasers"`, `"pulse lasers"`, `"flamers"`, `"autocannons"`,
`"gauss rifles"`, `"machine guns"` and `"long toms"`. The part `"most skilled pilot"` has the value `"elite"`,
`"veteran"`, `"regular"` or `"green"`.

### Drop Zones in the File

A drop zone can be only a position, such as `[45, 180]`. To give its units a different start, write its parts:

```json
"drop zones": [[45, 180], { "at": [60, 180], "facing": "southeast", "square": "north" }]
```

| Part | Value | Start value |
|---|---|---|
| `"at"` | The position of the first unit | You must write it. |
| `"facing"` | The direction that the four units face | `"south"` |
| `"square"` | The direction from the first unit to the three other units | `"south"` |
| `"units"` | For a solo mission, the number of units that the player can bring to this drop zone, 1 to 4 | `4` |
| `"shift x"`, `"shift y"` | For a solo mission, the distance of the first unit from the center of its cell, -400 to 400. A cell is approximately 43 wide. If you move the drop zone in the editor, they become 0. | `0` |
| `"others"` | For a solo mission, the positions of the three other units from the first one, such as `[[0, -200], [0, -400], [0, -600]]`. The first number goes to the right along the columns, the second goes against the rows. If you change the **Direction of the Square** in the editor, this part goes away. | The square |

A direction is `"south"`, `"southeast"`, `"east"`, `"northeast"`, `"north"`, `"northwest"`, `"west"` or `"southwest"`. North
is the top of the screen.

The editor shows these directions in [**Drop Zone Settings**](#drop-zones). In a match, each player sees them, also a player
who has an earlier version of the game.

### Buildings in the File

If a building has a side, links or salvage, write it in the file. If an order, an objective or an event uses it, write
it also.
The other buildings stay on the map, but the file does not have them.

| Part | Value |
|---|---|
| `"type"` | The name of the building in **Map Features**. You must write it. |
| `"at"` | The position of the building. You must write it. |
| `"side"` | For a match map, `"team 1"`, `"team 2"`, `"third side"` or `"neutral"`. For a solo mission, `"allied"`, `"enemy"` or `"neutral"`. The start value is `"neutral"`. |
| `"controls"` | A list of the names of the buildings that it [controls](#links). These buildings have the side of their control, but not that of a power station. A building can have only one control. |
| `"salvage"` | The parts that the player gets for the capture of the building, such as `{ "Laser": 2, "C ER PPC": 1 }`. Only a solo mission has it. |
| `"label"` | The name that a player sees when the pointer is on the building, 1 to 40 characters. It replaces the name of the type. Do not use `[Campaign]` or `FITend` in it. |
| `"left alone"` | `true` or `false`. With `true`, the script of the mission does nothing with the building. A turret then fights for the enemy. Only a solo mission has it. If you change the side or the links of the building in the editor, or give it other parts at capture, the editor removes `"left alone"`. |
| `"animation"` | The number of the animation that the building shows from the start. The table below gives the types that have animations. |

[Building Settings](#building-settings) has the salvage, the label and the animation.

These building types have animations:

| Type | Animations |
|---|---|
| **Main Power (Off)**, **Auxiliary Power (Off)** | 1: it starts. 2: it operates. 3: it stops. Without an animation, it is off. |
| **Activation Marker**, **Runway Lights** | 1 to 3: a different set of lights |
| **Mech Repair Bay**, **Vehicle Repair Bay**, **Natural Gas Tower** | 1 to 3 |
| **Orbital Gun** | 1 to 4 |
| **Mobile Orbital Gun** | 1 to 7 |
| **Hyperpulse Generator** | 1 to 8 |
| **Engine Drill** | 1 |

A label can be one of the names that the game has. Then the game shows it in the language of the player:

- Base Headquarters, Camp Headquarters, Command Building, Garrison Building, Prison Barn
- Base Main Power, Sensor Power, Local Turret Power, Primary Turret Power, Secondary Turret Power, Perimeter Turret Power
- Northern Turret Power, Southern Turret Power, Eastern Turret Power, Western Turret Power
- East Turret Control, West Turret Control, Gate Turret Control, Orbital Gun Control

In a match, a player who has an earlier version of the game sees these names too. For any other label, that player sees the
name of the type.

### Units in the File

| Part | Value | Start value |
|---|---|---|
| `"type"` | The [name of the unit](#names-in-the-file). A 'Mech also has its variant, such as `"Mad Cat A"`. | You must write it. |
| `"at"` | The position of the unit | You must write it. |
| `"side"` | `"team 1"`, `"team 2"` or `"third side"`. In a solo mission, `"allied"` or `"enemy"`. | You must write it. |
| `"facing"` | `"southeast"`, `"northeast"`, `"northwest"` or `"southwest"` | `"southeast"` |
| `"pilot"` | `"green"`, `"regular"`, `"veteran"` or `"elite"`. A vehicle has a `"vehicle crew"`. | The editor selects it. |
| `"color"` | A paint, such as `"gray/blue"`. Refer to [Names in the File](#names-in-the-file). | The editor selects it. |
| `"equipment"` | All the weapons of the unit and their number, such as `{ "C ER PPC": 2 }`. Refer to [Equipment](#equipment). | The parts of the variant |
| `"comes in at"` | The time when the unit comes in, such as `"3:00"`, with a maximum of `"99:59"`. `"never"` is **Out of play**. With `"asleep"`, the unit is on the map without power until an [event](#events-in-the-file) wakes it. | At the start |
| `"repairs at"` | The strength, from 1 to 99 percent, at which the unit goes to a [repair bay](#repairs) of its side. | It does not go |
| `"focus fire"` | `true` or `false`. With `true`, the unit prefers the enemy that [most units of its side fire at](#focus-fire). | `false` |
| `"joins the player"` | `true` or `false`. With `true`, the player gets the unit during the mission. It must be `"allied"` and `"asleep"`. A maximum of 4 units of a solo mission can have it, and the mission can then have a maximum of 2 drop zones. If it is a 'Mech, its `"pilot file"` must be a pilot of the player. Without one, the editor selects a pilot of the player that has the nearest skill. The unit waits for the player's commands: it does not use its `"orders"` or its `"script"`. | `false` |
| `"group"`, `"place in group"` | The number of the group of the unit, from 1 to 32, and its place in the group, from 1 to 12. The scripts of a solo mission find the unit by these. If a unit has these settings, the editor puts no other units in its group. Of the units that join the player, put the 'Mechs before the vehicles. | The editor selects them. |
| `"shift x"`, `"shift y"`, `"shift rotation"` | The distance of the unit from the center of its cell, and its turn from `"facing"` in degrees. A cell is approximately 43 of these units. X increases to the east and Y to the north, to a maximum of 400. The units of a solo mission that you copy can have these. | 0 |
| `"unit file"`, `"pilot file"` | The name of a file of the game for a special unit or pilot, without `.fit`, such as `"PM207350"`. The name in `"unit file"` has a maximum of 8 characters. If the unit joins the player, the game reads its kind from this name: a vehicle must have a `V` in the name, and a 'Mech must have no `V`. The name in `"pilot file"` then has a maximum of 11 characters. A unit with a `"unit file"` cannot have `"equipment"`. | None |
| `"body"` | The number of a type of the game, 1 to 9999. The unit then looks and moves as that type. It must be a 'Mech for a 'Mech, and a vehicle for a vehicle. An Elemental Carrier and a unit that joins the player cannot have it. Some units of the missions that you copy have it. | The body of its type |
| `"script"` | The name of [a script that you wrote](#a-script-for-a-unit) for the unit, without `.abl`. The unit then does not use its orders. | It uses its orders |
| `"orders"` | One order, or a list of a maximum of 16 orders | `"attack"` |

In `"equipment"`, `{}` removes all weapons. The unit keeps the sensor, the ECM and the probe of its variant if you do
not write a different one. To remove one of them, give it the number 0.

### Orders in the File

```json
"orders": [
  { "do": "go to", "path": [[150, 150], [180, 156]], "speed": "run" },
  { "do": "sentry", "until": { "seconds": 60 } },
  { "do": "destroy structure", "target": "west turret" }
]
```

| Part | Value | Start value |
|---|---|---|
| `"do"` | `"attack"`, `"sentry"`, `"guard"`, `"go to"`, `"patrol loop"`, `"patrol linear"`, `"destroy structure"`, `"destroy unit"`, `"ambush"`, `"escort"`, `"none"`, `"withdraw"` or `"start over"`. Refer to [Orders](#orders). | You must write it. |
| `"path"` | A list of 1 to 16 positions. `"go to"`, `"patrol loop"` and `"patrol linear"` must have it. | None |
| `"target"` | The name of a building for `"guard"` and `"destroy structure"`. The name of a unit for `"destroy unit"` and `"escort"`. | None |
| `"any enemy"` | For `"destroy unit"`, `true` or `false`. With `true`, the unit goes to its target, but attacks each enemy that it meets. | `false` |
| `"wall"` | For `"destroy structure"`, the position of a wall or a bridge. Do not write a `"target"` with it. | None |
| `"direction"` | For `"escort"`: `"ahead"`, `"ahead right"`, `"right"`, `"behind right"`, `"behind"`, `"behind left"`, `"left"` or `"ahead left"`. As an alternative, use a number of degrees from 0 to 359, from the front of the unit to its left | `"ahead"` |
| `"rounds"` | For the two patrols, 0 to 999. 0 has no end. | `0` |
| `"delay"` | For the orders that move, 0 to 9,999 seconds | `0` |
| `"move and fire"` | For the orders that move, `true` or `false` | `false` |
| `"engage"` | `"zero"`, `"short"`, `"medium"`, `"long"`, or 0 to 10,000 meters | `"short"` |
| `"chase"` | 275 to 10,000 meters. The unit stops its attack on an enemy that is farther than this. It is never less than `"engage"`. | `650` |
| `"least value"` | 1 to 10,000. The unit attacks only an enemy that has this value or more. Refer to [the text below](#the-value-of-an-enemy). | `1` |
| `"tactic"` | One of the [tactics](#names-in-the-file) | `"default"` |
| `"speed"` | `"walk"` or `"run"` | `"walk"` |
| `"until"` | The conditions that end the order. Refer to the table below. | None |

The parts of `"until"` have the same functions as the fields in [A Sequence of Orders](#a-sequence-of-orders):

| Part | Value |
|---|---|
| `"seconds"` | 1 to 9,999 |
| `"hit"` | `true` |
| `"enemy within"` | 1 to 10,000 meters |
| `"damaged to"` | 1 to 99, the part of its health in percent |
| `"destroyed"` | The name of a building or a unit |
| `"wall destroyed"` | The position of a wall or a bridge |
| `"captured"` | The name of a building or a vehicle |

`"none"` and `"withdraw"` can have only `"until"`. `"start over"` has no other parts. If an order has no end, do not
write an order after it.

#### The Value of an Enemy

A unit attacks the enemy that has the highest value. A 'Mech has a value of some thousands, a turret 50, and most vehicles
20 to 80. The larger tanks of the expansion have 200 to 1,000.

The game multiplies the value:

- by 4 if the enemy is nearer than 30 m, by 2.5 if it is nearer than 60 m, and by 1.5 if it is nearer than 140 m
- by 2 if the unit attacks that enemy now
- by 1.5 if the enemy attacks the unit

For example, a unit with a **Least Enemy Value** of 200 attacks 'Mechs, but no small vehicle or turret that is not near it.

### Objectives in the File

| Part | Value | Start value |
|---|---|---|
| `"do"` | `"destroy all enemies"`, `"destroy units"`, `"destroy buildings"`, `"guard units"`, `"guard buildings"`, `"capture units"`, `"capture buildings"`, `"move to area"`, `"hold buildings"`, `"destroy enemies"`, `"let no enemy leave"`, `"guard force"` or `"decided by events"`. Refer to [Objectives](#objectives) and [Events in the File](#events-in-the-file). | You must write it. |
| `"description"` | The text that the player reads, with a maximum of 44 characters | The name of the objective |
| `"targets"` | A list of the names of 1 to 10 buildings or units. The objectives for units and buildings must have it. | None |
| `"number"` | How many of the targets or units are necessary. For `"let no enemy leave"`, how many units withdraw before it fails. | All. For `"let no enemy leave"`, 1. For `"guard units"` in a solo mission, only the first unit, or all if one of them joins the player. |
| `"at"` | The position of the area. `"move to area"` must have it. | None |
| `"radius"` | The radius of the area, from 1 to 5,000 meters | `75` |
| `"who"` | `"one unit"`, `"all units"` or `"all allies"` | `"one unit"` |
| `"clear of enemies"` | `true` or `false`. It must have `"all units"` or `"all allies"`. | `false` |
| `"force"` | For `"guard force"`: `"own"`, `"allies"` or `"enemies"` | `"own"` |
| `"type"` | For `"destroy enemies"` and `"guard force"` in a solo mission, a type of unit without its variant, such as `"Mad Cat"` | All types |
| `"withdrawn count"` | `true` or `false`. A `"type"` cannot have it. | `false` |
| `"own script"` | `true` or `false`. For `"decided by events"`: [your part of the script](#your-part-of-the-script-of-a-mission) decides the objective, not an event. | `false` |
| `"time limit"` | 1 to 999 minutes, or a text such as `"10:30"` | None |
| `"reward"` | 0 to 9,999,999 resource points in a solo mission | `0` |
| `"primary"` | `true` or `false` | `true` |
| `"marker"` | `true` or `false` | `false` |
| `"complete previous"` | `true` or `false`. The first objective cannot have it. | `false` |
| `"lost once primaries are won"` | `true` or `false`. Only a secondary objective can have it. | `false` |

`"destroy enemies"` must have a `"number"` or a `"type"`. For a match map, the two teams together can have 8 objectives.
The box in the editor shows 3 targets of an objective, but the file can have 10.

In a solo mission, write a `"number"` for `"guard units"` with more than one unit. In this example, the player must keep
the two trucks safe:

```json
{ "do": "guard units", "targets": ["truck 1", "truck 2"], "number": 2 }
```

### Events in the File

An event makes something occur during the battle. It has a name, conditions and actions:

```json
"events": {
  "relief": {
    "when": { "captured": "headquarters", "by": "team 1" },
    "do": [
      { "say": "Team 1 has the headquarters." },
      { "wait": "0:30" },
      { "bring in": ["relief 1", "relief 2"] },
      { "orders": { "do": "guard", "target": "headquarters" }, "for": ["relief 1", "relief 2"] }
    ]
  },
  "last minutes": {
    "when": { "time left": "2:00" },
    "only if": { "not": { "captured": "headquarters" } },
    "do": { "earthquake": "headquarters", "within": 300, "strength": 60 }
  }
}
```

In this example, two units come in 30 seconds after team 1 captures the headquarters. If no team has the headquarters
2 minutes before the end, an earthquake occurs there.

| Part | Value |
|---|---|
| `"when"` | One condition, or a list. The event occurs at the moment when all of them are true. You must write it. |
| `"only if"` | One condition, or a list. The game examines them only at the moment of `"when"`. If one of them is not true, the event does not occur. |
| `"do"` | One action, or a list of a maximum of 50 actions. They occur in the sequence of the list. You must write it. |
| `"again"` | `true` lets the event occur each time that `"when"` becomes true. The start value is `false`, and the event occurs one time. It cannot have `"salvage"`. |
| `"always"` | `true` lets the event occur again and again while `"when"` is true. Only a solo mission has it, and an event cannot also have `"again"`. |

An event with `"always"` can have the actions that keep something as it is, such as `"gate"`, `"power"` and `"switch"`. It
cannot have `"wait"`, `"say"`, `"voice"`, `"orders"`, `"earthquake"`, `"support"`, `"salvage"`, or `"bring in"` with
`"asleep"`. It also cannot have `"chance"` in `"only if"`. For a `"strike"`, put a counter, a timer or a switch in
`"when"`: without it, the event calls a strike for each picture that the game draws.

A mission can have 200 events. If the host leaves a match, the events continue in the game of the next host. Each
computer unit also continues with the order that it does, and the time of that order does not start again. But a patrol
counts its **Rounds** again from the first round.

In a map with 232 computer units, each unit can have approximately 250 orders, with the orders that events give to it. If
one unit has more, all the units start again from their first order in the game of the next host. A map with fewer units
has room for more orders.

#### Conditions

A force is `"team 1"`, `"team 2"` or `"third side"`. In a solo mission, it is `"player"`, `"enemy"` or `"allied"`. Where
the table shows a building, you can also write the position of a wall or a bridge, but not for `"captured"`.

A time in an event is minutes and seconds, such as `"3:00"`, with a maximum of `"99:59"`.

| Condition | True when |
|---|---|
| `"time": "5:00"` | The mission is 5 minutes old. |
| `"time left": "2:00"` | The [time limit](#time-limit) has 2 minutes left. |
| `"captured": "tower"` | A unit captured the building. With `"by": "team 1"`, only while team 1 has it. |
| `"destroyed": ["lab", "tower"]` | There was sufficient damage to destroy all these buildings. With `"at least": 1`, one of them is sufficient. |
| `"damaged": "lab"`, `"to": 50` | The building has 50 percent damage or more. |
| `"near": "lab"`, `"who": "team 1"` | A unit of the force is less than 100 meters from the building. |
| `"units left": "team 2"`, `"at most": 3` | The force has 3 units or fewer in the battle. |
| `"fighting": ["guard 1", "guard 2"]` | One of the computer units has a target, which is an enemy that it attacks. |
| `"after": "relief"`, `"seconds": 60` | The event "relief" started 60 seconds before. |
| `"objective": 1`, `"of": "team 1"`, `"is": "done"` | The first objective of team 1 is a success. For a failure, write `"failed"`. |
| `"any of": [...]` | One or more of the conditions in the list are true. |
| `"not": { ... }` | The condition is not true. |
| `"chance": 25` | 25 times in 100. You can use it only in `"only if"`. |

A solo mission also has these conditions:

| Condition | True when |
|---|---|
| `"units lost": "enemy"`, `"at least": 4`, `"how": "captured"` | 4 units of the enemy are captured. `"how"` can also be `"destroyed"`, `"destroyed or withdrawn"` or `"withdrawn"`. The start value is `"destroyed"`. |
| `"switch": "ambush"`, `"is": "on"` | The [switch](#switches-counters-and-timers) is on. `"off"` is also possible. |
| `"counter": "captures"`, `"is": "at least"`, `"number": 2` | The counter has 2 or more. `"at most"` and `"exactly"` are also possible. |
| `"timer": "help"` | The timer is at 0. With `"left": 10`, it has 10 seconds or less. |
| `"alarm": "raised"`, `"seconds": 5` | The alarm of the base started 5 seconds before. `"not raised"` is also possible. |
| `"gate": "south gate"`, `"is": "open"` | The gate is open. A destroyed gate is open. `"closed"` is also possible. |
| `"all of": [...]` | All the conditions in the list are true. |

- `"units lost"` can have a list of the names of units. Without `"at least"`, all the units are necessary. For a force that
  is `"captured"` or `"withdrawn"`, write `"at least"`.
- In a solo mission, `"near"` can have the name of a unit. With `"train": 1` in place of `"who"`, it is the first train.
- `"destroyed"` with `"train": 1` has the numbers of the cars, such as `[2, 3]`.
- `"units left"` with `"awake": true` counts the units that have power, and the units that come into the battle later.
- In a solo mission, `"near"` with `"any state": true` also counts units that are asleep, destroyed, or not in the battle.
  For a force, it is about one unit, and that unit must be in the battle and awake, or destroyed.
- `"near"` can also have a position, such as `[120, 140]`.
- For `"near"`, `"within"` sets the distance, from 1 to 5,000 meters.
- For `"near"` and `"fighting"`, `"at least"` sets how many units are necessary. `"all"` is all of them.
- `"who"` and `"units left"` can have a list of the names of units.
- In a solo mission, `"objective"` has no `"of"`.

#### Actions

| Action | Result |
|---|---|
| `"wait": "0:30"` | The actions after this one start 30 seconds later. |
| `"wake": ["guard 1"]` | The units get power. They must have `"comes in at": "asleep"`. |
| `"bring in": ["relief 1"]` | The units come into the battle. They must have `"comes in at": "never"`. |
| `"orders": { ... }`, `"for": ["guard 1"]` | The units stop their orders and do these. Write one order or a list. A unit that is on the first of these orders continues it from its position, with the new speed, tactic and distance to engage. Refer to [Orders in the File](#orders-in-the-file). An order that can have a `"target"` must have one here. `"destroy structure"` must have a `"target"` or a `"wall"`. |
| `"say": "The gate is open."` | A line of text shows in the chat. In a solo mission, it shows above the battle. |
| `"voice": "objective complete"` | The computer speaks one of its lines. |
| `"alarm": "on"` | The alarm of the base starts. `"off"` stops its sound. `"alarm": "raised"` is still true then. |
| `"destroy": ["bridge gate"]` | This destroys the buildings. |
| `"damage": ["lab"]`, `"to": 50` | The buildings get damage, to 50 percent. |
| `"side": ["tower"]`, `"is": "team 1"` | The buildings go to a different side. This is not a capture. |
| `"capture": ["tower"]`, `"is": "allowed"` | Units can capture the buildings. With `"refused"`, they cannot. |
| `"gate": ["south gate"]`, `"is": "open"` | The gate stays open. `"closed"` keeps it closed, and `"free"` lets it move again. |
| `"objective": 1`, `"of": "team 1"`, `"is": "done"` | The objective is a success. With `"failed"`, it is a failure. |
| `"reveal": "lab"`, `"within": 200` | The players see the area of 200 meters around the building. |
| `"marker": 1`, `"of": "team 1"`, `"at": [120, 140]` | The marker of the objective moves to this position. |
| `"strike": "lab"`, `"with": "small artillery"` | An artillery strike hits the building. The start value is `"large artillery"`. |
| `"earthquake": "lab"`, `"within": 500`, `"strength": 100` | An earthquake occurs around the building. It causes damage to buildings, and 'Mechs can fall. |
| `"train speed": 8`, `"train": 1` | The train runs at this speed. At `0`, it stops. Only a solo mission has this action. |

A solo mission also has these actions:

| Action | Result |
|---|---|
| `"switch": "ambush"`, `"is": "on"` | The switch goes on. `"off"` is also possible. |
| `"counter": "captures"`, `"change": "add"`, `"number": 1` | The counter gets 1 more. A number below 0 takes away. `"set"` gives it the number. `"by chance"` gives it a number from 0 to this number, which is from 1 to 9,999. If there is no number, it is 1. |
| `"timer": "help"`, `"seconds": 30` | The timer starts at 30 seconds. |
| `"power": ["tower"]`, `"is": "off"` | The buildings go off. `"on"` is also possible. To stop the turrets of a generator, write the turrets, not the generator. |
| `"contact": ["tower"]`, `"is": "shown"` | The buildings are contacts for the player when a unit sees them. With `"on sensors": true`, the sensors also find them. `"hidden"` is also possible. |
| `"animation": ["gun"]`, `"picture": 3` | The buildings show this picture. `"plain"` is the picture at the start. `"with": "captures"` uses the number of a counter. |
| `"salvage": "lab"`, `"parts": { "ER PPC": 3 }` | The player gets these parts for the capture of the building or the vehicle. A vehicle with parts can always be captured. |
| `"support": "sensor probe"`, `"number": 1` | The player gets one more. A player who has five or more gets none. `"small artillery"`, `"large artillery"`, `"camera drone"` and `"by chance"` are also possible. |
| `"sound": "transmitter"` | The game plays the sound. `"alarm"`, `"perimeter alarm"`, `"orbital gun"` or the number of a sound are also possible. |
| `"close repair bay": ["bay 1"]` | The units of the map do not go to these repair bays. Units with `"repairs at"` go to a different bay. The units of the player can still use them. |
| `"end mission": "won"` | The mission ends. `"lost"` and `"by its objectives"` are also possible. |

These settings are for a solo mission only:

- `"objective"` can have `"silent": true` for no voice and no music. In place of the usual ones, `"spoken"` and `"music"`
  give the numbers of a voice and a piece of music.
- `"bring in"` can have `"asleep": true`. The units then have no power until a different event wakes them.
- `"strike"` can have `"by": "enemy"`. It then falls only where a unit of the enemy sees the position. `"seconds"` sets the
  time before it falls, from 3 to 60, and `"scatter"` sets a distance in meters.
- `"side"` makes the buildings contacts for the player when a unit sees them. With `"hidden": true`, it does not change
  their contacts. To remove a contact, use `"contact"` with `"hidden"`.
- `"alarm"` can have `"silent": true`. The alarm then starts without a sound.
- `"gate"` can be `"as it is"`. The gate then stays open or closed.
- `"marker"` can have `"with"` and the name of a unit, or `"train"` and a number, in place of `"at"`.

These rules are for all the actions:

- `"reveal"`, `"strike"` and `"earthquake"` can also have a position, such as `[120, 140]`.
- Two more numbers move a position away from the middle of its cell, such as `[120, 140, 12, -5]`. They are from -30 to 30.
- For a match map, `"say"`, `"voice"` and `"reveal"` can have `"to": "team 1"` or `"to": "team 2"`. Without it, they are
  for all the players.
- For a solo mission, `"reveal"` can have `"to": "player"` or `"to": "enemy"`. Without it, it is for the player.
- The text of `"say"` has a maximum of 100 characters. It cannot contain `#`, `//` or `/*`.
- The lines of `"voice"` are `"objective complete"`, `"objective failed"`, `"secondary objective failed"`, `"two minutes
  left"`, `"thirty seconds left"`, `"artillery available"` and `"sensor probe available"`.
- The game gives the usual warning before a strike. A strike and an earthquake are not from a team.
- The strength of an earthquake is in percent, from 1 to 100.
- The speed of a train is in meters a second, from 0 to 45. `"train"` is its number in `"train cars"`, and the start value
  is 1. A train without an `"engine"` cannot move.
- If an event or an objective is about the capture of a building, units can capture the building from the start of the
  battle. To prevent this, use `"capture"` with `"allowed"` in a different event. Units cannot capture the building before
  that event occurs.
- If an objective has `"complete previous"`, its success counts only after the objective above it is a success or a
  failure. An event can occur before that, and the game keeps its result.

If only events can make an objective a success, write `"do": "decided by events"` for the objective. Without a success
before the end of the mission, it is a failure.

A team must complete all its primary objectives to win. If one of two things must be sufficient, use one primary objective
and an event. In this example, team 1 wins if it captures the headquarters, or if team 2 has no units left:

```json
"objectives": {
  "team 1": [{ "do": "capture buildings", "targets": ["headquarters"], "description": "Capture the headquarters" }],
  "team 2": [{ "do": "capture buildings", "targets": ["headquarters"], "description": "Capture the headquarters" }]
},
"events": {
  "team 2 is out": {
    "when": [{ "time": "1:00" }, { "units left": "team 2", "at most": 0 }],
    "do": { "objective": 1, "of": "team 1", "is": "done" }
  }
}
```

Write the same event for team 1. The first minute gives the units of the players time to land.

The command [`--map play`](#play-without-a-player) shows when each event occurred. If an event did not occur, it shows
the condition that was not true.

### Solo Missions in the File

This is the full text of a solo mission:

```json
{
  "format": 1,
  "kind": "solo",
  "title": "The Patrol",
  "technology base": "inner sphere",
  "briefing": {
    "objectives": "Destroy the Clan patrol before it leaves.",
    "description": "A Clan patrol is near the headquarters."
  },
  "settings": { "resource points": 50000, "drop weight": 300, "camera drones": 1 },
  "force": {
    "units": [
      { "type": "Commando A", "equipment": { "Laser": 1, "Machine Gun": 2 } },
      { "type": "Harasser", "number": 3 }
    ],
    "pilots": ["Hawk", "Siren"],
    "parts": { "Laser": 4 }
  },
  "shop": {
    "starts with": "inner sphere",
    "units": { "Mad Cat A": 2, "Atlas A": "none", "Harasser": "no limit" },
    "parts": { "C ER PPC": 1 },
    "pilots": { "Isis": "none" }
  },
  "drop zones": [[45, 180]],
  "units": {
    "leader": {
      "type": "Mad Cat A", "at": [180, 204], "side": "enemy", "pilot": "elite",
      "orders": [
        { "do": "patrol linear", "path": [[180, 204], [240, 204]], "rounds": 3 },
        { "do": "withdraw" }
      ]
    },
    "escort": {
      "type": "Bulldog", "at": [180, 210], "side": "enemy",
      "orders": { "do": "escort", "target": "leader", "direction": "behind" }
    }
  },
  "objectives": [
    { "do": "destroy all enemies", "description": "Destroy the patrol", "time limit": 20, "reward": 5000 }
  ]
}
```

| Part | Value | Start value |
|---|---|---|
| `"technology base"` | `"inner sphere"` or `"clan"` | `"inner sphere"` |
| `"briefing"` | The texts `"objectives"`, `"description"`, `"tactical warnings"` and `"tactical notices"` | Empty |
| `"settings"` | The parts of a team, and `"camera drones"` from 0 to 5. The maximum of `"drop weight"` is 1,200 tons. | The start values of a team |
| `"force"` | The `"units"`, `"pilots"` and `"parts"` that the player starts with | None |
| `"shop"` | The changes to the shop | The shop of the technology base |

In `"force"`:

- Each unit has a `"type"`. It can also have a `"number"` from 1 to 50, and `"equipment"`.
- `"pilots"` is a list of names. For some pilots, the game has a second file, with different skills. To use it, give the
  name of the file, such as `"PMW00086"` for the second Siren.
- `"parts"` gives the number of each part, from 1 to 1,000.

In `"shop"`:

- `"starts with"` is `"inner sphere"`, `"clan"` or `"nothing"`.
- `"units"` and `"parts"` give `"none"`, `"no limit"` or a number from 1 to 1,000 to each name.
- `"pilots"` gives `"for sale"` or `"none"` to each name, or to the name of a second file.

### Names in the File

You can write capital letters or small letters in these names. Each 'Mech has the variants `A`, `W` and `J`, such as
`"Mad Cat A"`.

```
Clan 'Mechs:          Cougar, Hunchback IIC, Loki, Mad Cat, Masakari, Nova Cat, Shadow Cat, Thor, Turkina, Uller,
                      Vulture
Inner Sphere 'Mechs:  Atlas, Awesome, Bushwhacker, Catapult, Centurion, Commando, Firestarter, Hollander II, Hunchback,
                      Jagermech, Mauler, Raven, Stiletto
Large tanks:          Alacorn, Bulldog, Condor, LRM Carrier, Manticore, Pilum, Regulator, Rommel, Shrek, Von Luckner
Small tanks:          APC, Armored Car, Centipede, Elemental Carrier, Harasser, J. Edgar, Pegasus, Saracen,
                      Savannah Master, SRM Carrier, Striker
Other vehicles:       Aerospace Spotter, Ambulance, Ammo Truck, Armed Farm Truck, Armed Flatbed, Artillery Loader,
                      Compact Car, Coupe, Farm Truck, Flatbed, Fuel Truck, Hot Rod, Hover Limo, Light Transport, Limo,
                      Mine Layer, Mine Sweeper, Mobile Artillery, Mobile HQ, Old Car, Ordnance Truck, Pickup,
                      Racing Car, Refit Truck, Salvage Rig, Salvage Rig (Clan), Sedan, Semi Tractor, Sports Car,
                      Sports Coupe, Swiftwind, Twin-Nose Car, Van
Infantry:             Elemental (solo missions only)
```

These are the parts for `"equipment"`, `"force"`, `"shop"` and `"salvage"`. The Clan parts start with `C`.

```
Lasers:               Small Laser, Laser, Pulse Laser, Large Laser, Large ER Laser, Large PS Laser, Large X Pulse Laser,
                      C ER Laser, C Pulse Laser, C Large ER Laser, C Large PS Laser
PPCs and flamers:     PPC, ER PPC, C ER PPC, Heavy Flamer, C Heavy Flamer
Autocannons:          Light Autocannon, Autocannon, Hvy Autocannon, Lt. Ultra Autocannon, C Lt. Ultra Autocannon,
                      C Ultra Autocannon, C Hvy Ultra Autocannon, Light LBX Autocannon, LBX Autocannon,
                      Heavy LBX Autocannon, C Light LBX, C LBX Autocannon, C Heavy LBX Autocannon
Rifles:               Light Gauss Rifle, Gauss Rifle, C Gauss Rifle, Rail Gun
Machine guns:         Machine Gun, C Machine Gun
Long-range missiles:  LRM Rack, LR Missile/15, LR Missile/20, C LR Missile Rack, C LR Missile/15, C LR Missile/20
Short-range missiles: SR Missile Pack, SR Missile/6, ST SR Missile Pack, Heavy Thunderbolt, C SR Missile Pack,
                      C SR Missile/6, C ST-SR Missile Pack, C ST-SR Missile/6
Artillery:            Long Tom, Sniper Cannon
Sensors of 'Mechs:    Sensor - Basic, Sensor - Intermed, Sensor - Advanced, C Sensor - Basic, C Sensor - Adv
Sensors of vehicles:  Vehicle Sensor, Adv Vehicle Sensor
ECM and probes:       Guardian ECM, C ECM Suite, Beagle Probe, C Active Probe
```

These are the pilots for `"force"` and `"shop"`, the colors and the tactics:

```
Pilots:               Baron, Beast, Blaze, Burnout, Countess, Dragon, Falcon, Fiend, Firestorm, Gator, Goblin, Gunman,
                      Hawk, Hitman, Hunter, Isis, Lynx, Mantis, Mystique, Outlaw, Paingod, Rebel, Ronin, Rooster,
                      Scarab, Siren, Skater, Spice, Thunder, Vixen
Colors:               red/white, white/red, gold/navy, orange/gold, tan/gold, black/red, black/white, gray/blue,
                      gray/red, black/yellow, copper/gray, copper/black, navy/red, navy/gold, tan/gray, tan/copper,
                      red/gray, red/yellow, yellow/black
Tactics:              default, attack rear, joust, hit and run, swarm, death from above, ram at times, ram,
                      fire from long, fire from medium, fire from short, no pursuit, stop to fire, run away, flank left,
                      flank right, close in, hold and fire
```

For the names of the buildings, look at **Map Features**. The [command](#the-map-command) `show NAME --types` also lists
them.

## The Map Command

The map command makes, examines and plays maps without the window of the editor. You type it in a Command Prompt. An AI
assistant can also use it to make a full map.

```
MCRedux.exe --map <what> <NAME> [options] [--data <game folder>] [--json]
```

1. Do the [setup](#install-the-editor) of the editor.
2. Open a Command Prompt.
3. Go to the game folder. For example, type `cd /d "C:\Games\MechCommander Gold"`.
4. Type the command. For example, type `MCRedux.exe --map check NAME | more`.

A Command Prompt does not wait for the game or the editor. Without `| more`, the text of the command comes after the
next prompt. To make a script wait for the command, write `start /wait` before it:

```
start /wait MCRedux.exe --map build NAME
```

`MCEditor.exe` has the same command. If you are not in the game folder, give the folder with `--data`.

On a Mac, give the command to the program in the app of the game. For example, write this in a Terminal:

```
"/Applications/MechCommander Redux HD/MechCommander Redux HD.app/Contents/MacOS/MechCommander Redux" --map check NAME
```

The game folder must contain the folder `Teditor` from an [installed editor](#do-the-setup). A Terminal waits for the
command.

| Command | Function |
|---|---|
| `check NAME` | Shows the mistakes in the [text file](#the-text-file-of-a-mission) with their lines. Then it shows the same problems as the [Problems pane](#the-problems-pane). |
| `build NAME` | Does the work of `check`. If no problem stops a save, it writes all the files that the game uses. |
| `show NAME` | Shows the buildings, the units, the drop zones, the objectives and the events of the map. It also shows the numbers that [scripts](#write-scripts) use. |
| `show NAME --at 180,180 --size 60` | Shows one area, with its ground and its heights. |
| `show NAME --types` | Shows the names of all the things that you can put on the map. If you do not have a map, use one of the game, such as `starbase`. |
| `picture NAME` | Makes a picture of the map from above, with positions and names. The file is `NAME.png` in the current folder. |
| `play NAME` | [Plays the map](#play-without-a-player) and shows what occurred. For a campaign, it plays the first mission. |
| `new NAME` | Makes a new map with an empty mission. It does not replace a map or a mission. |
| `new NAME --from MAP` | Makes a copy of a map and its mission, and tells you what the copy does not have. The map can be one of the maps of the game. If a match map and a solo mission have the same name, such as `river`, write `river.mpk` for the match map or `river.sol` for the solo mission. |
| `edit NAME FILE` | Changes the map with a [list of changes](#the-list-of-changes). |
| `read NAME` | Writes the text file of a map that does not have one, such as a map from a different person. If the map has [its own script](#your-part-of-the-script-of-a-mission) with a different name, the command also writes `NAME_OWN.abi`. |
| `pack NAME` | Writes a [package](#give-a-map-to-other-players) of a map or of a campaign, which you can send to other players. |
| `campaign NAME` | Examines the text of a [campaign](#make-a-campaign) and each of its missions. |
| `add FILE`, `remove NAME`, `list` | Puts a map package in the folder `Maps`, removes it, or shows the packages in the folder. |

`NAME` is the name of the files of the map. For a map of the game, you can also use the name that the game shows. Put a
name with spaces in quotation marks. You cannot change a map of the game. Make a copy of it first.

If the text file of the map has mistakes, `show` and `picture` do not show the mission. `check` shows the mistakes.

| Option | Commands | Function |
|---|---|---|
| `--at 180,180` | `show`, `picture` | The column and the row of the center of an area |
| `--size 60` | `show`, `picture` | The number of cells on each side of the area, from 3 to 720. Without this option, the area has 60. |
| `--out FILE.png` | `picture` | The name of the file for the picture |
| `--size 180` | `new` | The size of the map: 120, 180 or 240 tiles. Without this option, the map has 120. |
| `--ground sand` | `new` | The first surface: `grass` or `dirt` for Port Arthur, `sand` or `ash` for Cermak |
| `--water 10`, `--forest 20`, `--hills 30` | `new` | The coverage, as in [The New Map Box](#the-new-map-box). Without these options, the ground is flat and empty. |
| `--seed 7` | `new` | A number from 1 to 1,000,000. A different number gives different positions to the water, the forest and the hills. |
| `--check`, `--build` | `campaign` | `--check` examines the campaign, which the command does without an option also. `--build` first does the work of `build` for each mission that is not up to date. |
| `--solo` | `new` | Makes a solo mission. Without this option, the map is a match map. |
| `--data "C:\Games\MCG"` | All | The game folder |
| `--json` | All | Gives the result as JSON, for a program or an AI assistant |

The command also gives a number to the script that started it:

| Number | Result |
|---|---|
| 0 | The command did its work. |
| 1 | The map has a problem that stops a save. For `play`, the game stopped too early. |
| 2 | The command did not do its work. The text gives the cause. |

With `--json`, the result of `check` and `build` has `"stops a save"` and the list `"problems"`. Each problem has
`"what"`, and it can have `"line"`, `"at"`, `"type"` and `"name"`. If the command did not do its work, the result has
`"error"`.

The editor can be open at the same time. If the command changes the map that is open, the editor [reads its files
again](#change-the-file).

Two commands do not change the same map at the same time. The second command waits for a maximum of 10 seconds. If the
first command does not stop in that time, the second command changes nothing, and its text tells you this. The editor also
does not open, save or delete a map while a command changes it.

If you stop a command while it writes a map, the files of the map can be incomplete. The next command restores them, and
its text tells you this.

### Commands for a Full Map

This procedure makes the map `cross` and the mission in [An Example](#an-example).

1. Make the ground:

   ```
   MCRedux.exe --map new cross --size 120 --ground grass --forest 15 --seed 7 | more
   ```

2. In the game folder, write this list in the new file `changes.json`:

   ```json
   [
     // A yard at the center of the map
     { "remove": "Trees", "area": [147, 147, 212, 212] },
     { "paint": "Concrete 1", "area": [165, 165, 194, 194] },
     { "place": "Headquarters Building", "at": [180, 180] },
     { "place": "Turret Control", "at": [190, 169] },
     { "place": "Laser Turret", "at": [157, 172] },
     { "place": "Laser Turret", "at": [202, 172] },
     // A road from each drop zone to the yard
     { "remove": "Trees", "area": [33, 150, 60, 210] },
     { "remove": "Trees", "area": [300, 150, 327, 210] },
     { "lay": "Dirt Road", "path": [[48, 180], [162, 180]] },
     { "lay": "Dirt Road", "path": [[197, 180], [312, 180]] }
   ]
   ```

3. Change the map with the list:

   ```
   MCRedux.exe --map edit cross changes.json | more
   ```

   The text shows two problems, because the map does not have its mission at this step.

4. Put the text of [the example](#an-example) in `Data\Missions\cross.mission.json`.
5. Find the mistakes:

   ```
   MCRedux.exe --map check cross | more
   ```

6. Correct each mistake. Then do step 5 again.
7. Write the files for the game:

   ```
   MCRedux.exe --map build cross | more
   ```

8. Make a picture. Then look at `cross.png` in the game folder:

   ```
   MCRedux.exe --map picture cross | more
   ```

9. Play the map for 10 minutes of its battle:

   ```
   MCRedux.exe --map play cross --minutes 10 | more
   ```

The game then shows the map in its list of maps.

### The List of Changes

The list is JSON, and it can contain comments. Each change has one of these words, with a value:

| Change | It also has | Function |
|---|---|---|
| `"paint": "Grass"` | `"area"` | Paints the ground. |
| `"lay": "Paved Road"` | `"path"` or `"area"` | Puts a road, a wall, a bridge or a different overlay along the path or in the area. |
| `"trees": "Forest"` | `"area"` | Puts forest on the tiles. `"Spray Trees"` puts single trees there. |
| `"height": 12` | `"area"` | Gives the ground a height from 0 to 60. The maximum in the editor is 128. |
| `"raise": 3` | `"area"` | Raises the ground by this number. A negative number lowers it. |
| `"flatten": [150, 150, 209, 209]` | None | Makes this area flat at its average height. |
| `"place": "Hangar"` | `"at"`, and optionally `"look"` | Puts a building or a tree there. `"look"` is the number of its direction, from 1. |
| `"remove": "Hangar"` | `"at"` or `"area"` | Removes these things. `"Trees"` removes forest and trees. `"Everything"` removes all things. |

- `show NAME --types` gives the names. You can write capital letters or small letters.
- `"area"` is `[column, row, column, row]` of two opposite corners. The change applies to each tile that the area
  touches.
- `"path"` is a list of 1 to 256 positions. A path goes only along columns and rows. A path that ends at its start
  makes a closed wall.
- Put a gate on the center of a tile. It replaces the wall there.
- `"remove"` with `"at"` removes one thing. If a building is on a road, it removes the building, and the road stays. To
  remove the two, use `"Everything"` with an `"area"`.
- If a building of the other terrain set has the same name, write the set after it, such as `"Hangar (Cermak)"`.

A list can have 1,000 changes and a size of 1 MB. One change of height, water or single trees can have 6,400 tiles.

The command does all the changes or none. If one change is not possible, the text gives its number and the cause. You
cannot remove a thing that the mission uses. First remove it from the text file.

`"paint"`, `"lay"` and `"trees"` can change only a part of an `"area"`. For example, a road cannot be on water. The other
tiles of the area get the road, and the text shows how many tiles stayed as they were. A `"path"` must be possible on all
its tiles.

The list does not put units, drop zones or sides on the map. These are in the text file.

### Play without a Player

`play` starts the game with no person at the controls. The game has no window and no sound, and it is faster than a
usual battle. The map must have the files that `build` writes. After each change, use `build` again.

- On a match map, only the units and the turrets of the map fight. The teams have no units of players. As a result, an
  objective can fail at the start. If a team wins, the battle continues to the end of the time.
- In a solo mission, the units of the [player](#the-force-and-the-shop) land and stay there. With `--attack`, they go to
  the nearest enemy and attack it.

To examine the events of a match map, make a copy. Add units that act as the teams:

1. Type `MCRedux.exe --map new test --from NAME`.
2. In `test.mission.json`, add units with the side `"team 1"` or `"team 2"`. Give them a path to the location of the
   event.
3. Use `build test`. Then use `play test`.

`--minutes 10` sets the time in the battle, from 1 to 60 minutes. Without this option, the time is 5 minutes. A battle of
14 minutes takes approximately 2 minutes.

The result shows these things:

- When a unit came in, withdrew, or was damaged too much to continue
- When a unit started the next of its orders, and the cause
- Which units, buildings, walls and bridges the battle destroyed, and which side captured a building
- Which objectives are complete, and which failed
- Which side won
- The position of each unit at the end
- Which units did not move

The times in the result are the times that the [events](#events) use. The first second is 0:00.

If a unit starts the same order again, the text does not show it again. The text shows an event 3 times at most, and then
the number of times that it occurred. With `--json`, the result shows each start of an order and each event.

## Keyboard Shortcuts

| Keys | Function |
|---|---|
| Ctrl+N | New map |
| Ctrl+O | Open |
| Ctrl+S | Save |
| Ctrl+Z, Alt+Backspace | Undo |
| F1 | Open this guide |
| Shift+F1 | Open the part of this guide about the tool |
| Ctrl+Y | Redo |
| Ctrl+X, Shift+Delete | Cut |
| Ctrl+C, Ctrl+Insert | Copy |
| Ctrl+V, Shift+Insert | Paste |
| Ctrl+Shift+V | Paste without the ground |
| Ctrl+D | Duplicate |
| Ctrl+A | Select all |
| Ctrl+F | Find on the map |
| Ctrl+Shift+F | Search **Map Features** |
| Ctrl+Tab | Next page of **Map Features** |
| + | Zoom in |
| - | Zoom out |
| Spacebar | Drag the view |
| G | Show or hide the grid |
| F7 and F8 | Darker or lighter picture |
| Esc | Stop the tool, or cancel the selection |
| E, Delete, Backspace | Erase |
| T | Spray trees |
| Up Arrow | Raise the ground |
| Down Arrow | Lower the ground |
| H | Make the ground hilly |
| F | Flatten the ground |
| L | Link buildings |
| U | Unlink buildings |
| D | Damage |
| R | Repair |
| Left Arrow and Right Arrow | Turn the building or unit before you put it on the map |
| Enter | End a path |

Number keys select a terrain. Shift and a number key select an overlay.

| Key | Port Arthur | Cermak | With Shift |
|---|---|---|---|
| 1 | **Dirt** | **Ash** | **Forest** |
| 2 | **Grass** | **Sand** | **Regular Wall** |
| 3 | **Rough Grass** | **Rough Sand** | **Runway** |
| 4 | **Mountain** | **Fungus** | **Wooden Wall** |
| 5 | **Cliffs** | **Cliff** | |
| 6 | **Water** | **Sludge** | **Paved Road** (Cermak: **Road**) |
| 7 | **Concrete** | **Concrete** | **Dirt Road** (Cermak: **Fissure**) |
| 8 | **Crops** | **Tarmac** | **Bridge** |
| 0 | | | **Rocks** |

The underscore key selects **Heavy Wall**.

## Command-Line Options

```
MCEditor.exe [-d|--data <game folder>]
```

| Option | Function |
|---|---|
| `-d`, `--data` | Gives the game folder. If `MCEditor.exe` is not in the game folder, use this option. |

To make or examine a map without the window of the editor, use the option `--map`. Refer to [The Map
Command](#the-map-command).

To use `--data` each time, make a shortcut:

1. Make a shortcut to `MCEditor.exe`.
2. Open the **Properties** of the shortcut.
3. Change **Target**. For example: `"C:\Tools\MCEditor.exe" --data "C:\Games\MechCommander Gold"`
4. Click **OK**.

## Problems and Solutions

| Problem | Solution |
|---|---|
| "...isn't a MechCommander Gold folder: it has no SYSTEM.CFG." | Move `MCEditor.exe` into the game folder. As an alternative, use the option `--data`. |
| "The map editor didn't find MechCommander Gold." (on a Mac) | Start the game. Then open the editor again. As an alternative, use the option `--data`. |
| "...has neither the Mission Editor's files (a Teditor folder) nor its setup..." | Click **Browse...**. Then select the drive of the CD or the folder that contains `Teditor`. |
| "Couldn't make...", "Couldn't copy..." or "Couldn't write..." during setup | Windows does not let the editor write in the game folder. Move the game out of `C:\Program Files` to a different folder, such as `C:\Games`. |
| You clicked **Exit** in the **Mission Editor Setup** box | Start the editor again. The box opens again. |
| "Couldn't write..." or "Couldn't copy..." when you save | Make sure that the file is not read-only and that no other program uses it. Make sure that the disk is not full. Then save again. The files of the map stay as they were before the save. |
| "The game is putting an update in place..." | Wait until the game starts. Then open the editor again. |
| "The game's last update stopped partway..." | Start the game. Then open the editor again. |
| "The editor does not know 3 of this map's objects..." | You can continue. The objects stay in the map when you save it. |
| "The Redux HD briefing map and minimap of...weren't drawn..." | You can use the map. The game shows the 1998 pictures. |
| "The Redux HD briefing map of...was saved without these marks..." | Two marks are at the same position, or a mark is at the edge of the map. Move these things. Then save again. |
| "The map is saved. The...at cell...cannot move in the game..." | Move the unit to ground that units can enter. The status bar shows the cell below the pointer. |
| "The map is saved. These units cannot move in the game..." | Move each unit to ground that units can enter. To find a unit, double-click its line in the **Problems** pane. |
| A picture in **Map Features** is gray | Push Esc to cancel the selection. |
| **Undo**, **Cut** and **Paste** do not operate | Close the settings of the unit or the **Objectives** box. |
| The incorrect team wins a match | Open the map. Then save it again. This corrects a map on which the two teams have different numbers of primary objectives. |
| "This map has no mission yet..." | Add a unit or a drop zone. The editor then examines the mission. |
| "The...file is already used by MechCommander..." | Type a different name. The names of the maps of the game are not available. |
| "You can edit this map..." | You can continue. The editor cannot read all of the map's script. Refer to [Change One of the Maps of the Game](#change-one-of-the-maps-of-the-game). |
| "...is the briefing of...Save...under another name." | The two missions have a file with the same name. The briefings of the match map NAME are `isNAME.txt` and `cNAME.txt`. The briefing of the solo mission NAME is `NAME.txt`. Save the map with a different name. |
| "The last save of this map stopped before its end..." | The last save of the map stopped before its end. Some buildings and trees are not on the map. Put them on the map again. If you have a copy of the file, use the copy. |
| "Not all of the copy of...could be read..." | Examine the units, the objectives and the events. Then save the map. |
| "The editor does not know 3 of this mission's units..." | A save removes these units from the mission. To keep them, save the map with a different name. |
| "Order 2, Attack, never ends..." | Set a condition that ends this order. As an alternative, remove the orders after it. Refer to [A Sequence of Orders](#a-sequence-of-orders). |
| "The editor stopped before it had written all of..." | The last save of the map stopped before its end. The files of the map are as they were before it. If there is a recovery copy, open it. If there is none, make your last changes again. |
| "Couldn't put...back as it was..." | Make sure that the file is not read-only and that no other program uses it. Then start the editor again. |
| "Another program is writing..." | The map command changes this map now. Wait until it stops. Then do it again. |
| "Another program changed..." | Refer to [Change the File](#change-the-file). |
| "...has mistakes, so the map doesn't show what it says..." | Click **No**. Then correct the text. Refer to [Mistakes in the File](#mistakes-in-the-file). |
| The text of the map command is not in the console | Write `\| more` after the command. Refer to [The Map Command](#the-map-command). |

## What Is New

These functions are not in the 1998 editor:

- Maps of 180 and 240 tiles
- A mission as a [text file](#the-text-file-of-a-mission), and [commands](#the-map-command) that make, examine and play
  a map
- The match maps of the game with their missions, and a search in **Open Map**
- The commands to copy, to paste and to duplicate, with the ground or without it
- Search in **Map Features**, and **Find...** on the map
- The **Problems** pane
- A recovery copy every 2 minutes
- Units that the computer controls on a match map
- A maximum of 232 units in a solo mission (45 before)
- A third side, with its name and its ally
- A time for a unit to come into the battle
- A sequence of 16 orders for a unit, with the conditions that end them
- [Events](#events-in-the-file), such as reinforcements after the capture of a building, or an earthquake
- The missions of the game with their scripts as [events](#a-solo-mission-or-a-mission-of-a-campaign) that you can change
- [Switches, counters and timers](#switches-counters-and-timers) for the events of a solo mission
- Orders to destroy walls and bridges, to withdraw and to start again
- [Scripts that you write](#write-scripts) for a mission and its units. A save does not replace them.
- The weapons and the sensors of each unit
- A name and an animation for a [building](#building-settings)
- The directions of the units and of their square at a [drop zone](#drop-zones)
- 8 objectives, with more types, a number, a time limit and a reward
- The units, pilots and parts that the player of a solo mission starts with and can buy
- Time of day and weather
- Match options, and a menu command for the time limit
- A maximum of 65,536 turrets (64 on a match map and 200 in a solo mission before)
- 20 more buildings and objects, 24 more vehicles, and Elementals for solo missions
- [Map packages](#give-a-map-to-other-players), with an author and a version, that a player puts in one folder
- [Campaigns](#make-a-campaign) of your solo missions, in one package
- A preview in the game
- Briefing pictures for Redux HD
- Panes that you can move, a dark theme, and clear text at all Windows scales

## Write Scripts

This section is for persons who know the script language of the game (ABL). [Orders](#orders) and [events](#events) do
most tasks without a script. When they cannot do a task, write a script. A save does not change your scripts. A [map
package](#give-a-map-to-other-players) contains them.

NAME is the name of the map.

### Your Part of the Script of a Mission

1. Make the file `Data\Missions\NAME_OWN.abi`.
2. Write one or more of these functions in it. You can also write other functions there, before these.
3. Save the map. The script of the mission then includes your file.
4. [Play the map](#play-without-a-player).

**Save As...** gives the new map a copy of your file. If the new name has a different file `_OWN.abi`, the editor asks you
before it replaces that file. If only the map that you replace has such a file, the editor tells you that the new mission
will use it. To stop the save, click **Cancel**.

A copy does not get the other files that your file includes. If only the package of an added map has such a file, the
editor and the [map command](#the-map-command) give its name in a note. Put the file in the game folder.

| Function | When the game does it |
|---|---|
| `OwnStart` | One time, at the start of the mission |
| `OwnPass` | Again and again, until the mission ends |
| `OwnLast` | At the end of each pass, after the script examines the objectives |

This example sets `Flag1` after 2 minutes, when a unit of the enemy is dead:

```
function OwnPass;

    code

        if ((gametime > 120.0) AND isDead(898)) then
            Flag1 = TRUE;
        endif;

endfunction;
```

- To keep a value from one pass to the next, write `static` before the variable: `static integer Count;`.
- `Flag1` to `Flag10` are for you. The scripts of the units can read them and set them.
- `gametime` is the time in seconds from the start of the mission.
- To find the number of a unit or a building, use the command [`show NAME`](#the-map-command). If you add or remove a
  unit or a building, these numbers can change. Then examine them again.
- The number of a unit that joins the player changes with the number of lances that the player brings. Write
  `JoiningUnits` for the first of these units, `JoiningUnits + 1` for the second, and so on. The 'Mechs are first, then
  the vehicles. `show NAME` gives you the words for each unit.
- In a match, each game does `OwnStart`, `OwnPass` and `OwnLast`. If only the game of the host must do a part, write it
  after `if (isServer) then`.

Your part of the script can decide an objective:

1. Select **Decided by Events** for the objective.
2. Write `"own script": true` for it in the text file of the mission. In a solo mission, the editor then writes nothing for
   this objective. Your script must also decide it at the end of its time, and end the mission after a failure.
3. Write all of these lines in `OwnPass`, after your condition. This example makes the first objective a success:

```
if (checkObjectiveStatus(0) == INCOMPLETE) then
    setObjectiveStatus(0, SUCCESS);
    Objective_0_Decided = TRUE;
    VictoryLevel = VictoryLevel + 1;
endif;
```

- 0 is the number of the first objective. For the second objective, write 1 in each of the three places.
- Always set `Objective_0_Decided`. Without it, the mission does not end.
- `VictoryLevel` counts the primary objectives that are a success. For a secondary objective, do not write its line.
- For a failure, write `FAILED`, and do not write the line with `VictoryLevel`.
- In a match, the objectives of team 2 have the numbers after those of team 1. For them, write `ClanVictoryLevel`.

### A Script for a Unit

1. Write the script. The archive `MISSION.FST` contains the scripts of the 1998 units.
2. Put it in the folder `Data\Missions\Warriors`, with the extension `.abl`. Its name can have only the letters A to Z,
   numbers, spaces, `-`, `.` and `_`. Do not end the name with `Orders`.
3. Open the [settings of the unit](#unit-settings).
4. In **Own script**, type the name of the file without `.abl`. In the text file of the mission, write
   `"script": "lookout"`.
5. Save the map.

If your script includes files that you wrote, put them in `Data\Missions\Warriors` also. The map package or the `.dpk`
file then contains them. If the script came with an added map from a different person, use a copy of that map: the copy puts
the script in that folder. As an alternative, put it there yourself. If the script is not there, the editor cannot write the
package.

The unit then does only what its script tells it to do. Its orders, the orders from an event and **Goes for repairs at
(%)** have no function. More than one unit can use the same script.

This script makes a unit wait for `Flag1`. The unit then goes to a position and stays there:

```
module Lookout : integer;

const
    #include_ "OConst.abi"
    #include_ "UnitConst.abi"

type

var

    integer Result;

function Init;

    code

        Orders.defaultBrainInit;
        Orders.initOrders;

endfunction;

code

    initOrders;

    if (Flag1) then
        Result = MoveTo(-1685.0, 2325.0);
    endif;

    return(1);

endmodule.
```

A script does not use the column and the row for a position. Calculate the two numbers from them:

- The first number is (column + 0.5) × 42.67 − H.
- The second number is H − (row + 0.5) × 42.67.

H is 7,680 for a map of 120 tiles, 11,520 for 180 tiles and 15,360 for 240 tiles. The example uses the position
`[140, 125]` on a map of 120 tiles.

### Find a Mistake in a Script

The editor reads your scripts as the game does. The [Problems pane](#the-problems-pane) and the command
[`check`](#the-map-command) show the file, the line and the mistake:

```
The script relief_OWN.abi has a mistake on line 9: undefined identifier.
```

Correct that line. Then you can save the mission. Until then, **File > Save Map Only** saves the map without its mission.

If the game does not have a file that the scripts use, the editor cannot examine the scripts. A note gives the name of
that file. Put it in the game folder.

A script can be correct and not do what you want. To see what it does, [play the map](#play-without-a-player).

## What the Editor Writes for Scripts

This section is for persons who change the files of the game with a text editor. NAME is the name of the map. Each save
in the editor replaces these files. To keep your changes to a mission, make them in its [text
file](#the-text-file-of-a-mission) or in [the scripts that you write](#write-scripts).

**Time of day and weather** are in `Data\Missions\NAME.fit`:

```
[GameScale]
l[256] VisualRangeTable =
	2,2,2,2,2,2,2,2,5,5,6,6,8,8,10,10,
	...

[Environment]
st TimeOfDay = "Night"
st Weather = "Rain"
```

- `VisualRangeTable` gives how many tiles a unit sees from each height. Write all 256 values. The 1998 game also reads
  this table.
- `TimeOfDay` is `Day`, `Dusk` or `Night`. If it is not there, the mission is in the day.
- `Weather` is `Clear`, `Rain`, `Downpour`, `LightSnow`, `Snow` or `Blizzard`. If it is not there, the weather is clear.
- Write only one `[Environment]` block. The game reads only the first block.

The 1998 game ignores the `[Environment]` block.

**The third side** is in the `[Teams]` block of the same file:

```
[Teams]
b AlliedTeam = FALSE
st ThirdSide = "Pirates"
st ThirdSideAlly = "Team 1"
```

If `ThirdSide` is not there, the name is Renegades. If `ThirdSideAlly` is not there, the third side fights the two
teams.

**The data for the room** are in `Data\Savegame\NAME.mpk`:

```
[Multiplayer]
st Needs = "ManyTurrets ComputerUnits ManyUnits WeatherPlay"
ul MissionTime = 1200

[MatchOptions]
st Sensors = "off"
st Pilot = "veteran"
```

`Needs` is not there if all games can use the map. `MissionTime` is the time limit in seconds. It is not there if the
map has no time limit.

A launcher can also set the values of a match. Refer to [Premade Matches](MANUAL.md#premade-matches).

## Glossary

| Term | Definition |
|---|---|
| Ally | A side that fights on the same side as a team |
| Cell | One of the 9 parts of a tile |
| Computer unit | A unit that the computer controls |
| Contact | A mark on the map for a unit or a building that the units of the player find |
| Control building | A building that controls the buildings that you link to it |
| Counter | A number that events change and wait for |
| Drop zone | The position where the units of a player come into the battle |
| Drop weight | The maximum weight of the units that a team can bring |
| Engage radius | The distance at which a unit starts to attack |
| Event | A part of a mission that makes something occur during the battle |
| Host | The player who opens the room for a match |
| JSON | A format for data as text. Many programs use it. |
| Map | The ground and the things on it |
| Map package | One file, `NAME.mcgmap`, which contains all the files of a map |
| Match map | A map for two teams of players |
| Mission | The data for one battle: units, drop zones, objectives and settings |
| Neutral | A building that is on no side |
| Overlay | A thing on a tile, such as a road, a wall or forest |
| Primary objective | An objective that a team must complete to win |
| Salvage | The parts that a player gets in a battle |
| Script | The file of a mission that tells the game what occurs and when |
| Side | Team 1, Team 2, the third side or neutral |
| Solo mission | A mission for one player |
| Switch | A name that events turn on and off, and wait for |
| Terrain set | The art for the ground and the buildings: Port Arthur or Cermak |
| Text file | The file `NAME.mission.json`, which contains a mission as text |
| Tile | One square of the ground |
| Timer | A time that an event starts, and that other events wait for |
| Unit | A 'Mech or a vehicle |
| Vertex | The corner of a tile |
