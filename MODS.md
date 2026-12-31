# MechCommander Redux HD: Mods

A mod changes the game: a faster vehicle, a new weapon in the shop, other pictures. This guide tells you how to play
with a mod, and how to make one. Mods work in the single-player game. They do not work in multiplayer games or in fan
campaigns.

- [Play with a Mod](#play-with-a-mod): [Two or More Mods](#two-or-more-mods),
  [Mods and Saved Games](#mods-and-saved-games)
- [What a Mod Can Change](#what-a-mod-can-change)
- [Make a Mod](#make-a-mod): [The Files of a Mod](#the-files-of-a-mod), [mod.json](#modjson),
  [How Mods Join](#how-mods-join)
- [The Mod Command](#the-mod-command)
- [An Example](#an-example)
- [What Does Not Work](#what-does-not-work)

This guide uses these conventions:

- **Bold** text is a name that the game shows.
- `This text` is the name of a file, or text that you type.
- A *part* is a weapon or other equipment of a 'Mech or a vehicle.

## Play with a Mod

1. Start the game.
2. In the main menu, click **MODS**.
3. Click **OPEN FOLDER**. The game opens the folder `Mods`.
4. Put the mod in this folder. The mod can be a folder or a zip. You do not have to unzip it.
5. Go back to the game. The mod is in the list, and it is off.
6. Click the mod. Its page shows what it changes.
7. Click **TURN ON**.
8. Start a campaign, load a saved campaign, or start a solo mission. The mod is then in the game.

You do not have to start the game again. An update of the game does not change the folder `Mods`.

To stop a mod, click **TURN OFF**. To remove it, click **REMOVE**. The game puts it in the Recycle Bin on Windows, or
in the Trash on a Mac. The files of the game do not change when you use a mod.

The folder `Mods` is in the folder of the game. Give each mod its own folder or zip in it:

```
MechCommander Redux HD
  Mods
    Fast Carrier
      pv20400.fit
    New Guns.zip
```

If files are in `Mods` without a folder of their own, the game does not use them. **MODS** then shows a row with their
names.

If the game cannot make the folder `Mods`, Windows protects the folder of the game. Make the folder `Mods` yourself.

### Two or More Mods

You can use more than one mod at the same time. If two mods change the same value, the game uses the mod that is higher
in the list. The page of the mod shows these values. To use the values of the mod on the page,
click **USE THIS MOD'S**. This moves the mod above the other one in the list.

To move a mod in the list, drag it. You can also hold Shift and press Up or Down.

### Mods and Saved Games

- A saved campaign keeps the changes of its mods. You can turn off or remove a mod, and the campaign continues with the
  same values.
- Pictures, sounds and movies are not in the save. If you remove the mod, the game shows its own.
- A save cannot keep more than 2 MB of scripts and other files that the game uses in full. If a mod has more, the save
  needs the mod. Do not remove it.
- If the mods that are on now are different from those of the save, **LOAD GAME** asks you which mods to use. A save from
  a battle always uses its own mods.
- When you add a mod to a campaign in progress, its new weapons and units come into the shop. Your company does not get
  the money, units and pilots with which the mod starts a new campaign.

## What a Mod Can Change

| What | Files |
|---|---|
| Weapons and other parts: damage, recharge time, range, weight, price, ammunition | `data\objects\compbas.csv` |
| A new weapon, in a line of that file that the game does not use | `data\objects\compbas.csv` |
| The order and the pictures of the parts in the shop | `data\objects\objsort.rsp`, `data\art\logart\comp.rsp` |
| What the shops sell, and how much | `data\missions\ispur.fit`, `clanpur.fit` and `purchase` files |
| 'Mechs and vehicles: armor, speed, weight, jump range, price, equipment | `data\missions\profiles\pm*.fit`, `pv*.fit` |
| The descriptions of 'Mechs and vehicles | `data\objects\desc.fit` |
| Pilots and vehicle crews | `data\missions\warriors\*.fit` |
| The money, units and pilots at the start of a campaign | `data\savegame\start0.pkk`; `xstart0.pkk` for Desperate Measures |
| Pictures | `data\art`, `data\sprites`, `data\tiles` |
| Sounds and movies | `data\sound`, `data\movies` |
| Scripts, which control how the computer plays | `.abl` and `.abi` files in `data\missions` |

A new map or a new mission is not a mod. Put it in a [map package](EDITOR.md#give-a-map-to-other-players). A new
campaign is also a [package](EDITOR.md#make-a-campaign).

## Make a Mod

1. Make a folder. Its name is the name of the mod.
2. Put the changed files in it.
3. [Examine the mod](#the-mod-command) with `--mod check`.
4. Put the folder in `Mods`, and play the game with it.
5. Make one zip of the mod with `--mod pack`, and send the zip to other players.

Make the changes in a copy of the file from the game. Most of these files are in the archives `ART.FST`, `MISC.FST`,
`MISSION.FST`, `SHAPES.FST` and `TERRAIN.FST` in the folder of the game. To take a file out of an archive, you must
have a different program. Redux HD does not contain one.

For the `.fit` file of a 'Mech, a vehicle or a pilot, you can also write a new file with only the values that you change.
The game uses its own values for all the others. The [example](#an-example) shows this. For a shop, use the full file.

### The Files of a Mod

- **Position**: you can put the files directly in the folder of the mod. The game knows its own files by their names.
  If the game has two files with one name, or if the file is new, use the full path. For example, `data\art\new.tga`.
- **Archives**: a mod can also contain `.fst` archives. If the mod has a file in an archive and also outside it, the
  game uses the file that is outside.
- **Text files**: a mod can contain a `Read me.txt` for the player. The game ignores it.
- **Private files**: all the files in the folder go into the zip, but not programs and saved games. Do not keep other
  private files in it.
- **Programs and saved games**: the game does not use them. **MODS** shows the files that the game leaves out, with the
  cause.
- **Names**: use only English letters, digits and usual marks in the names of the files.
- **Limits**: a mod can have 5,000 files and 512 MB.

### mod.json

`mod.json` gives the facts about a mod. It is a text file in the folder of the mod. A mod works without it. If you do
not have one, `--mod pack` writes it for you.

```json
{
  "format": 1,
  "id": "fast-carrier-e5e9a645",
  "name": "Fast Carrier",
  "version": "1",
  "authors": [
    "Your name"
  ],
  "summary": ""
}
```

| Name | Text |
|---|---|
| `format` | Always `1`. It is necessary. |
| `id` | The mark of the mod. It has small letters `a` to `z`, digits and hyphens, and a maximum of 48 of them. Do not change it when you make a new version. Without it, `--mod pack` does not replace the last zip of the mod. |
| `name` | The name that **MODS** shows. Without it, the game uses the name of the folder or the zip. |
| `version` | One to four numbers, with periods between them, such as `1` or `1.2`. |
| `authors` | A list of a maximum of 8 names. |
| `summary` | One or two sentences about the mod, with a maximum of 400 characters. A letter with an accent counts as two. |

Only `format` is necessary. If two mods that are on have the same `id`, the game uses the one with the higher version. A mod
has only one `mod.json`.

### How Mods Join

The game compares each file of a mod with its own file. It uses only the values that are different. Thus two mods can
have the same file and work together. For example, one mod changes the speed of a vehicle, and a second mod changes its
armor. The game uses the two changes.

There is a *clash* if two mods give different values to the same thing. The game then uses the value of the mod that is
higher in the list. All the other changes of the two mods stay.

Pictures, sounds, movies, scripts and missions are different: the game uses the full file. If two mods have the same
one, the game uses the file of the higher mod.

## The Mod Command

The mod command examines, packs and adds mods. You type it in a Command Prompt.

```
MCRedux.exe --mod <what> <mod> [options] [--data <game folder>] [--json]
```

1. Open a Command Prompt.
2. Go to the folder that contains the folder of your mod.
3. Type the command, with the folder of the game after `--data`:

```
"C:\Games\MechCommander Redux HD\MCRedux.exe" --mod check "Fast Carrier" --data "C:\Games\MechCommander Redux HD" | more
```

A Command Prompt does not wait for the game. With `| more`, the text comes before the next prompt.

On a Mac, type the command in a Terminal. The folder of the game is `MechCommander Gold`, adjacent to the app:

```
"/Applications/MechCommander Redux HD/MechCommander Redux HD.app/Contents/MacOS/MechCommander Redux" --mod check "Fast Carrier" --data "/Applications/MechCommander Redux HD/MechCommander Gold"
```

If you are in the folder of the game, `--data` is not necessary. If a name has a space, put it in quotation marks. Close
the game before you use `add` or `remove`.

| Command | Function |
|---|---|
| `check MOD` | Shows what the mod changes, and what the game cannot use in it. The mod is a folder or a zip. |
| `check MOD MOD` | Does this for two or more mods, and shows their clashes. The first mod is the higher one. |
| `pack FOLDER` | Makes one zip of the mod in the current folder. If the mod does not have a `mod.json`, the command writes one. |
| `pack FOLDER FILE.zip` | Does this with a different name for the zip. |
| `add MOD` | Puts a copy of the mod in `Mods`. The mod is off. If `Mods` has the same version or an earlier version of the mod, the command puts that one in the Recycle Bin or the Trash. |
| `list` | Shows the mods in `Mods`, and which are on. If the game cannot read one, it shows the cause. To see what the game leaves out of a mod, use `check`. |
| `remove MOD` | Puts the mod in the Recycle Bin or the Trash. `MOD` is the name of the mod, of its folder or of its zip. |

| Option | Commands | Function |
|---|---|---|
| `--author "Your name"` | `pack` | The author in the new `mod.json`. Put commas between two or more names. |
| `--version 1.2` | `pack` | The version in the new `mod.json`. Without this option, it is 1. |
| `--data "C:\Games\MCG"` | All | The folder of the game |
| `--json` | All | Gives the result as JSON, for a program |

The command also gives a number to the script that started it:

| Number | Result |
|---|---|
| 0 | The command did its work. |
| 1 | `check` or `pack` did its work, and the game leaves out something of the mod. |
| 2 | The command did not do its work. The text gives the cause. |

## An Example

This mod makes the Elemental Carrier faster. You make it with a text editor, such as Notepad.

1. Make a folder with the name `Fast Carrier`.
2. Make a text file with this text:

```
FITini

[Engine]
uc MaxMoveSpeed = 24

FITend
```

3. Save it as `pv20400.fit` in the folder. This is the name of the file of the Elemental Carrier in the game. If the
   text editor adds `.txt` to the name, remove it.
4. Examine the mod. This example shows only the end of each command. Type the full command, as in
   [The Mod Command](#the-mod-command):

```
> --mod check "Fast Carrier"
Fast Carrier
It changes:
  Elem. Carrier (pv20400)
    Engine MaxMoveSpeed: 24, was 15
The game's own values are used where a file hasn't them:
  data/missions/profiles/pv20400.fit: 42 values, [Header] FileType first.
```

The speed is now 24, and it was 15. The file does not have the other 42 values, and the game uses its own for them. This
is correct for this mod.

5. Pack the mod:

```
> --mod pack "Fast Carrier" --author "Your name"
C:/My Mods/Fast Carrier.zip
  Fast Carrier 1, by Your name, 2 files, 1 KB
  C:/My Mods/Fast Carrier/mod.json
  It's new: it says the mod's name, version and authors. Change it as you like, but not its id.
  The game's own values are used where a file hasn't them:
    data/missions/profiles/pv20400.fit: 42 values, [Header] FileType first.
  Whoever gets it puts it in the Mods folder of the game's folder.
```

6. Add the mod to your game:

```
> --mod add "Fast Carrier.zip"
Added Fast Carrier 1, by Your name
  C:/Games/MechCommander Redux HD/Mods/Fast Carrier.zip
  It's off. Turn it on in MODS, in the game's main menu.
```

7. Look at the mods in your game:

```
> --mod list
1 mod added:
  Fast Carrier 1, by Your name: Fast Carrier.zip, off
```

8. In the game, click **MODS** and then **Fast Carrier**. The page shows the two speeds. Click **TURN ON**.

A second mod, `Slow Carrier`, has the same file with the speed 10. This is what `check` shows for the two:

```
> --mod check "Fast Carrier" "Slow Carrier"
Fast Carrier 1, by Your name
It changes:
  Elem. Carrier (pv20400)
    Engine MaxMoveSpeed: 24, was 15
The game's own values are used where a file hasn't them:
  data/missions/profiles/pv20400.fit: 42 values, [Header] FileType first.

Slow Carrier
It changes:
  Elem. Carrier (pv20400)
    Engine MaxMoveSpeed: 10, was 15
The game's own values are used where a file hasn't them:
  data/missions/profiles/pv20400.fit: 42 values, [Header] FileType first.

Two mods change the same thing here. The first one in the list is used:
  Elem. Carrier (pv20400) [Engine]: MaxMoveSpeed. Fast Carrier is used, not Slow Carrier.
```

To remove the mod, use its name:

```
> --mod remove "Fast Carrier"
Removed Fast Carrier 1, by Your name
  It's in the Recycle Bin.
```

## What Does Not Work

- **Co-op and matches**: the game plays them without mods. When you go into **MULTIPLAYER**, your mods come off. When
  you leave it, they are on again.
- **Fan campaigns**: a fan campaign plays as its author made it, without mods. Your mods are on again in the campaigns
  of the game.
- **A mod that changes most of the game**, together with other mods. Turn on only that mod.
- **The units of a solo mission**: they keep the values that the author of the mission gave them.
- **Files in the wrong position**: `--mod check` shows each file that the game cannot use, with the cause.
