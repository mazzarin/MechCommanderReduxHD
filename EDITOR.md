# MechCommander Redux HD: the Map Editor

With the map editor, you make maps and missions for MechCommander Redux HD ("Redux HD"). The editor is the program
`MCEditor.exe`. Its title bar shows "MechCommander Mission Editor". It operates only on Windows. You can play the game
without it.

**Start here**

- [What You Can Make](#what-you-can-make)
- [Install the Editor](#install-the-editor)
- [The Window](#the-window)
- [Make a Match Map](#make-a-match-map)
- [Make a Solo Mission](#make-a-solo-mission)

**The map**

- [The Ground](#the-ground): [Terrain](#terrain), [Height](#height), [Water](#water), [Roads and
  Walls](#roads-and-walls), [Bridges](#bridges), [Forest, Trees and Rocks](#forest-trees-and-rocks)
- [Buildings](#buildings): [Turrets](#turrets), [Gates](#gates), [Links](#links)
- [Units](#units): [Unit Settings](#unit-settings), [Orders](#orders), [A Sequence of
  Orders](#a-sequence-of-orders), [Equipment](#equipment), [When a Unit Comes into the
  Battle](#when-a-unit-comes-into-the-battle), [The Third Side](#the-third-side)
- [Drop Zones](#drop-zones)

**The mission**

- [Objectives](#objectives)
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
- [Limits and Compatibility](#limits-and-compatibility)
- [Change One of the Maps of the Game](#change-one-of-the-maps-of-the-game)

**Maps as text**

- [The Text File of a Mission](#the-text-file-of-a-mission): [The Parts of the File](#the-parts-of-the-file),
  [Buildings](#buildings-in-the-file), [Units](#units-in-the-file), [Orders](#orders-in-the-file),
  [Objectives](#objectives-in-the-file), [Solo Missions](#solo-missions-in-the-file), [Names](#names-in-the-file)
- [The Map Command](#the-map-command): [An Example](#an-example), [The List of
  Changes](#the-list-of-changes), [Play a Map without a Player](#play-a-map-without-a-player)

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
| 20 | **Link Buildings** | Connects a control building to the buildings that it controls. |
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
| Cell | The column and the row of the cell below the pointer. The [text file](#places-on-the-map) of a mission uses these numbers. |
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

The editor keeps the positions for the next start. It keeps different positions for each scale of Windows.

### Light and Dark Themes

The editor starts with the light or dark mode of Windows. To change the theme, click **View > Dark Theme**. The editor
keeps this change until you close it. If a Windows contrast theme is on, the editor uses the colors of that theme.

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

If a slope is too steep, the editor also moves the adjacent ground. If a building cannot stand on the new slope, the
editor removes it. If the building is a target, the editor asks you first.

**Flatten** on one tile uses the lowest corner of the tile. **Flatten** on a selection uses the average height.

### Water

1. Click the **Terrains** page.
2. Click **Water**.
3. Drag on the map.

The editor gives the tile and the ground around it one level. A lake can be at each height. You cannot put water on a
tile that has a building.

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
2. Click each tile that the bridge must cross.

The ends of a bridge connect to a road.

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
| Power station | Turret controls |

To link buildings:

1. Click **Tools > Link Buildings** (L). Dashed lines show the links that the map has.
2. Click the control building. A dashed line connects it to the pointer.
3. Click each building that it must control.
4. Click the control building again to stop.

A building can have only one control. A linked building goes to the side of its control. But a turret control keeps its
side when you link it to a power station.

To remove a link:

1. Click **Tools > Unlink Buildings** (U).
2. Click the linked building. To remove all the links of a control building, click the control building.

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

### Unit Settings

![The settings of a Mad Cat. Its order is to destroy a wall.](docs/editor/unit-settings.png)

To open the settings, double-click the unit. The title of the box is the name of the unit.

| Field | Function |
|---|---|
| **Alignment** | The side of the unit |
| **Variant** | The weapon variant. Only 'Mechs have it. |
| **Color** | The paint colors |
| **Pilot** | The skill of the pilot: **Green**, **Regular**, **Veteran** or **Elite**. A vehicle has a **Vehicle Crew**. |
| **Equipment** | The weapons and the sensors of the unit. Refer to [Equipment](#equipment). |
| **In play from the start**, **Comes in at**, **Out of play** | [When the unit comes into the battle](#when-a-unit-comes-into-the-battle) |
| **Orders** | The list of the orders of the unit. Refer to [A Sequence of Orders](#a-sequence-of-orders). |
| "Unit 0x382" | The number of the unit in the mission. A script uses this number. |

The other fields show the order that you select in the list:

| Field | Function |
|---|---|
| **Order** | What the unit does. Refer to [Orders](#orders). |
| **Engage Radius** | How near an enemy must be before the unit attacks: **Zero**, **Short** (150 m), **Medium** (350 m) or **Long** (650 m) |
| **Tactic** | How the unit attacks, such as **Attack rear**, **Fire from long** or **Flank left**. |
| **Move Speed** | **Walk** or **Run** |

If the unit is a target of an objective, a new alignment removes that objective. If the unit is the target of a
different unit, that unit gets the order **Attack**. If its orders are not correct for the new side, **Attack** replaces
them. The editor asks you first.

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
| **Withdraw** | It leaves the battle and the map. |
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
5. Push Enter.

A point cannot be on water, on a cliff or on a building.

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
| **Destroy Structure**, **Destroy Unit** | Weapons destroy the target. |
| **Guard**, **Escort** | Weapons destroy the structure or the unit. |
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

### Equipment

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

The rules are the same as for a refit in the game. A unit can have one sensor, one ECM, one probe and 32 weapons. If
the unit cannot have the parts, the box shows the cause and **OK** is gray.

To change many units in one step, first select them all. They must have the same type and the same variant. Then
double-click one of them.

### When a Unit Comes into the Battle

| Option | Result |
|---|---|
| **In play from the start** | The unit is on the map when the mission starts. |
| **Comes in at** | The unit comes in after this time. Type minutes and seconds, such as "3:00". The maximum is "99:59". |
| **Out of play** | The unit stays out of the battle. Only a script that you write can bring it in. |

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

If units cannot move from a drop zone, the [Problems pane](#the-problems-pane) shows a warning. If a team has 3 drop
zones, its command is gray.

## Objectives

An objective tells a team what to do to win. A solo mission can have 8 objectives. The two teams of a match map can have
8 together.

![The Objectives box. Three of its four rows have an objective.](docs/editor/objectives.png)

1. Click **Mission > Objectives - Team 1**. In a solo mission, click **Mission > Objectives**.
2. Select the objective in the first list.
3. Type a **Description** of 40 characters or less. The player reads this text in the game.
4. If the objective has a target, click the **...** button. Then click the target on the map.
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
| **Number** | How many of the units or buildings are necessary. If it is blank, all are necessary. **Guard Force** fails when the force has fewer units. **Let No Enemy Leave** fails when this number of units withdraws. |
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
| **Drop Weight** | 5 to 990 tons | 5 to 1,200 tons |
| **Technology Base** | Not available | **IS** or **Clan** |
| **Time Limit (min)** | Refer to [Time Limit](#time-limit). | 0 for no limit, or 3 to 999 |
| **Player Briefing...** | Not available | The texts of the briefing |

A new mission has 100,000 resource points and a drop weight of 990 tons.

**Mission > Description** is the text of a match map. It can have 360 characters.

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

A copied unit keeps its settings. If you did not copy the target of its order, the unit gets the order **Attack**. The
editor then shows a message.

### Undo

Push Ctrl+Z to undo the last step. Push Ctrl+Y to do the step again. One undo cancels all of one brush stroke, one cut
or one paste. You can also undo steps from before the last save.

If you undo a removal, the editor also adds the links, orders and objectives again.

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
| "This map has...computer units; a match holds 232." | Remove units until the map has 232. |
| "This map has too many objects for the original game." | Remove some things. Refer to [Limits and Compatibility](#limits-and-compatibility). |
| "A Turret Control isn't linked to a turret." | [Link](#links) the control. If it has no function, remove it. |
| "...is no longer on the map." | Give the unit a new [target](#orders). |
| "...has no target." | Give the unit a target. As an alternative, change its order. |
| "...is where it can't move." | Move the unit to a position from which it can move. |
| "This map has...objectives; a match holds 8." | Remove objectives until the two teams have 8 together. |
| "This mission has a guard objective but no time limit. It may never end." | Set a [time limit](#time-limit). |
| "The time limit of...is longer than the mission's." | Decrease the time limit of the [objective](#objectives). |
| "...guards only the first of its units. Give it a number." | Click **More...**. Then type the **Number** of units to guard. |
| "...is about 3 units, and the map has 2." | Decrease the number of the objective. As an alternative, add units. |
| "NAME.mission.json, line 12:..." | Correct that line of the [text file](#mistakes-in-the-file). The map does not show the mission of the file until then. |
| A note about the files of a map of the game | Refer to [Change One of the Maps of the Game](#change-one-of-the-maps-of-the-game). |

If a map has no units and no drop zones, the pane shows that the map has no mission. You can then use **Save Map Only**.

## Save and Recover

### Open a Map

1. Click **File > Open...** (Ctrl+O).
2. To find a map, type a part of its name in **Search**.
3. Select the map. The picture shows it.
4. Click **Open**.

The list has your maps first, and then the maps of the game. Each line shows the name of the map, "Match" or "Solo
mission", and "Yours" or "The game's". A map that you got from a different person is also "Yours".

The maps of the game have the names that the game shows in its list of maps. If two maps have the same name, the list
also shows the names of their files.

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

### Save

1. Click **File > Save...** (Ctrl+S).
2. If the map is new, type a **Map Name**. Then click **OK**.

A name must obey these rules:

- It has 1 to 8 characters.
- It contains only letters, numbers and underscores.
- It starts with a letter.
- It is not the name of a map of the game.

| Command | Function |
|---|---|
| **Save...** | Saves the map and its mission. |
| **Save As...** | Saves them with a new name. |
| **Save Map Only** | Saves the ground and the buildings, but not the mission. It does not examine the mission. |

Each save also writes the mission as [text](#the-text-file-of-a-mission).

The status bar shows "Saved" and the name. The editor then makes the pictures of the map for the briefing. You can
continue your work during this time.

### Recover a Map

The editor makes a recovery copy of a changed mission every 2 minutes. If the editor stops before you save, the next
start shows a question about the copy.

- To open the copy, click **Yes**. Then save it.
- To remove the copy, click **No**.

## Preview in Redux HD

The preview shows a match map in the game. It is not available for a solo mission.

1. Click **Mission > Preview in Redux HD**. The editor saves the map and starts the game.
2. Examine the map. You can move the view and zoom.
3. Click RESUME to start the battle. The computer units then obey their orders.
4. Click ABORT MISSION to close the game.

The game file `MCRedux.exe` must be in the same folder as `MCEditor.exe`.

## Give a Map to Other Players

Each player in a match must have the same files of the map.

A distribution file is one file (`.dpk`) that contains all the files of a map:

1. Save the map.
2. Click **File > Write Distribution File (DPK)...**.
3. Select a folder and a name.
4. Click **Save**. The editor plays a sound when the file is ready.

For a match map, the editor also saves the map before it writes the file. For a solo mission, it does not. It uses the
last save.

Redux HD does not open a `.dpk` file. To use a map in Redux HD, a player must have its files in the game folder. These
are the files, and they must go to the same folders:

| Folder | Files |
|---|---|
| `Data\Savegame` | `NAME.mpk` (match map) or `NAME.sol` (solo mission) |
| `Data\Missions` | `NAME.fit`, `NAME.abl` and each `NAME_*.abi` |
| `Data\Missions` | `isNAME.txt` and `cNAME.txt` (match map) |
| `Data\Missions` | `NAME.txt` and `campaignNAME.fit` (solo mission) |
| `Data\Missions\Warriors` | `NAMEParams.fit`, and `NAMEOrders.abl` if it is there |
| `Data\Missions\Profiles` | Each `x*.fit` that has the name of the map in its second line |
| `Data\Terrain` | Each `NAME.*` |

There is an `x*.fit` file only for units with **Custom** [equipment](#equipment). If the player must also change the
mission, add `Data\Missions\NAME.mission.json`.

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

The status bar can show more than one function, such as "REDUX HD: TURRETS, UNITS".

If the status bar shows "ANY GAME", the map must also be small enough for the 1998 game. If it is not, the [Problems
pane](#the-problems-pane) shows that the map has too many objects. A map for Redux HD does not have this limit.

## Change One of the Maps of the Game

You can open a match map of the game with its mission. You then save it with a new name. The map of the game stays as
it is.

1. Start the editor.
2. Click **Multiplayer Mission Editor**.
3. Click **Edit Mission**.
4. Select the map. Then click **Open**.
5. Read the notes in the [Problems pane](#the-problems-pane).
6. Change the map.
7. Click **File > Save As...**.
8. Type a new name. The editor does not accept the names of the maps of the game.
9. Click **OK**.

The editor reads the mission from the files that the game uses. These files can contain things that the editor cannot
change, such as music or lines that a person wrote in the script. When you save, these things are not in your copy. Each
note tells you one of them. The same notes are at the top of the [text file](#the-text-file-of-a-mission) of your copy.

> **CAUTION:** Examine the objectives before you save. For 32 of the match maps, a person wrote the script. These maps
> open without their objectives, and the notes tell you which objectives are not there.

For a solo mission or a mission of a campaign, you can open only the ground and the buildings. Then add your units, drop
zones and objectives.

## Keyboard Shortcuts

| Keys | Function |
|---|---|
| Ctrl+N | New map |
| Ctrl+O | Open |
| Ctrl+S | Save |
| Ctrl+Z, Alt+Backspace | Undo |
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

To use the option each time, make a shortcut:

1. Make a shortcut to `MCEditor.exe`.
2. Open the **Properties** of the shortcut.
3. Change **Target**. For example: `"C:\Tools\MCEditor.exe" --data "C:\Games\MechCommander Gold"`
4. Click **OK**.

## Problems and Solutions

| Problem | Solution |
|---|---|
| "...isn't a MechCommander Gold folder: it has no SYSTEM.CFG." | Move `MCEditor.exe` into the game folder. As an alternative, use the option `--data`. |
| "...has neither the Mission Editor's files (a Teditor folder) nor its setup..." | Click **Browse...**. Then select the drive of the CD or the folder that contains `Teditor`. |
| "Couldn't make...", "Couldn't copy..." or "Couldn't write..." during setup | Windows does not let the editor write in the game folder. Move the game out of `C:\Program Files` to a different folder, such as `C:\Games`. |
| You clicked **Exit** in the **Mission Editor Setup** box | Start the editor again. The box opens again. |
| "Couldn't write..." when you save | Make sure that the file is not read-only and that no other program uses it. Make sure that the disk is not full. Then save again. A full disk can also make the files of the mission incomplete. If this occurs, make space on the disk. Then save again. |
| "The game is putting an update in place..." | Wait until the game starts. Then open the editor again. |
| "The game's last update stopped partway..." | Start the game. Then open the editor again. |
| "The editor doesn't know 3 of this map's objects..." | You can continue. The objects stay in the map when you save it. |
| "The Redux HD briefing map and minimap of...weren't drawn..." | You can use the map. The game shows the 1998 pictures. |
| "The Redux HD briefing map of...was saved without these marks..." | Two marks are at the same position, or a mark is at the edge of the map. Move these things. Then save again. |
| "The...is placed in an invalid area..." | The unit cannot move from its position. Move it to different ground. |
| A picture in **Map Features** is gray | Push Esc to cancel the selection. |
| **Undo**, **Cut** and **Paste** do not operate | Close the settings of the unit or the **Objectives** box. |
| "This map has no mission yet..." | Add a unit or a drop zone. The editor then examines the mission. |
| **Help > Help Topics** does not open | Windows 10 and Windows 11 cannot open the 1998 help file. Use this guide. |

## What Is New

These functions are not in the 1998 editor:

- The commands to copy, to paste and to duplicate, with the ground or without it
- Search in **Map Features**, and **Find...** on the map
- The **Problems** pane
- A recovery copy every 2 minutes
- Units that the computer controls on a match map
- A maximum of 232 units in a solo mission (45 before)
- A third side, with its name and its ally
- A time for a unit to come into the battle
- Orders to destroy walls and bridges
- Time of day and weather
- Match options, and a menu command for the time limit
- A maximum of 65,536 turrets on a match map (64 before)
- 20 more buildings and objects
- A preview in the game
- Briefing pictures for Redux HD
- Panes that you can move, a dark theme, and clear text at all Windows scales

## What the Editor Writes for Scripts

This section is for persons who change the mission files with a text editor. NAME is the name of the map.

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
| Control building | A building that controls the buildings that you link to it |
| Drop zone | The position where the units of a player come into the battle |
| Drop weight | The maximum weight of the units that a team can bring |
| Engage radius | The distance at which a unit starts to attack |
| Host | The player who opens the room for a match |
| Match map | A map for two teams of players |
| Map | The ground and the things on it |
| Mission | The data for one battle: units, drop zones, objectives and settings |
| Neutral | A building that is on no side |
| Overlay | A thing on a tile, such as a road, a wall or forest |
| Primary objective | An objective that a team must complete to win |
| Script | The file of a mission that tells the game what occurs and when |
| Side | Team 1, Team 2, the third side or neutral |
| Solo mission | A mission for one player |
| Terrain set | The art for the ground and the buildings: Port Arthur or Cermak |
| Tile | One square of the ground |
| Unit | A 'Mech or a vehicle |
| Vertex | The corner of a tile |
