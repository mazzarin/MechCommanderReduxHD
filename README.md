# MechCommander Redux HD

**MechCommander Gold remastered: redrawn in HD, with light, weather, and night. One download which keeps itself up to
date with the latest features.**

It's still MechCommander Gold: the original's campaigns, missions and rules, rebuilt by
[MechCommander Redux](https://github.com/RevenantBob/MechCommanderRedux), with more than a hundred of the original's
bugs fixed.

Every new look is an option, so don't worry if you want that old school feel. You can have it + still benefit from the underlying upgrades.

## What Redux HD Adds

- **HD art.** Every mech, vehicle, building, tree and stretch of ground drawn again from the original's art, sharper and
  more detailed. The menus, briefing maps, and movies too.
- **Light and weather.** Shots, fires and explosions light up the battlefield. Missions at dusk, or at night with the
  headlights on, in rain, downpours with thunder, snow or blizzards.
- **Smooth motion.** Mechs walk and turn smoothly, and the view glides, at your screen's full resolution.
- **Sound.** Clearer music, effects and pilots' voices.
- **New menus.** Every screen remade for wide screens and for future additions to the game. The menus work from the
  keyboard too: for the room, briefing, PURCHASING and MECH BAY, press F7 for their MODERN style.
- **Maps.** Three of 1998's unreleased match maps, and dozens of the community's.
- **Multiplayer.** Breathing new life into the multiplayer menu, fully compatible with MechCommander Online.

You can see a full list of changes in [CHANGES.md](CHANGES.md).

## Download

**[⬇ The latest version](https://github.com/mazzarin/MechCommanderReduxHD/releases/latest)**:
the `-setup.exe` for Windows 10 or later, and the `-mac.pkg` for a Mac (Apple silicon, macOS 14 or later). For Linux
(x86-64), releases built with this repository's workflow have `MechCommanderRedux-linux-x64.AppImage` and
`MechCommanderRedux-linux-x64.tar.gz`; [INSTALL-Linux.txt](src/docs/INSTALL-Linux.txt) has the steps.

| | With HD | The original's look |
|---|---|---|
| Memory | 8 GB (16 GB recommended) | 4 GB |
| Free disk space | 10 GB | 2 GB |
| Graphics | Windows: a graphics card from 2016 on, or built-in graphics from 2020 on. Mac: any with Apple silicon. Linux: a Vulkan card | Any |

Linux needs glibc 2.39 or later (Ubuntu 24.04, Debian 13, Fedora 40), libcurl, and FUSE for the AppImage. The
Mission Editor is Windows only.

### Installing

The Windows installer is signed. The Mac's isn't yet, so macOS may stop it the first time:

- **Mac:** if you see *Not Opened*, click **Done**, not Move to Trash. Then open System Settings, **Privacy &
  Security**, and click **Open Anyway** next to the installer.
- **Windows:** if you still see *Windows protected your PC*, click **More info**, then **Run anyway**.

## More

- [MANUAL.md](MANUAL.md): each option, Mission Editor details, and the anonymous reports the game sends.
- [BUILDING.md](BUILDING.md): building on Windows, the Mac and Linux, and contributing.
- Bugs: [the issue tracker](https://github.com/mazzarin/MechCommanderReduxHD/issues), or the
  [Discord](https://discord.com/invite/R8GPvDVMxY).

## Credits and Legal

Redux HD is built on [MechCommander Redux](https://github.com/RevenantBob/MechCommanderRedux), RevenantBob's rebuild
of the original's code in modern C++. MechCommander Gold was made by FASA Interactive and published by MicroProse. The
community's map makers are named in the game, in CHOOSE MAP.

MechCommander Gold © 1999 Microsoft Corporation. All rights reserved. BattleTech material © 1998-1999 FASA Corporation.
Redux HD is an unofficial, non-commercial fan project, not affiliated with or endorsed by Microsoft or any other holder
of the MechCommander, BattleTech or MechWarrior trademarks and copyrights. This repository holds no game data. The HD
pack is free and may not be sold (the licence of NVIDIA's model that sharpened its sound effects requires this).
