# Testing on Linux with the game's files

The online run (`.github/workflows/linux.yml`) builds the game and runs the tests that need none of the game's files, as
Windows' does. The rest is for a Linux machine of your own, now and then: before the first Linux release, and after a change
to what only Linux has (its window, drawing, downloads or files).

`src/linux/test_with_game.sh` does it all, the quick parts first:

| Part       | What it does                                                                                              |
| ---------- | --------------------------------------------------------------------------------------------------------- |
| `battles`  | The battles recorded on the Mac, which must end the same here, or matches between the systems break; and a match between two games on this machine |
| `play`     | The game itself, started and playing a battle as on a PC without a graphics card, with no network          |
| `pictures` | The menus, the battle and the cursors, to look at beside a Mac's or a PC's                                 |
| `suite`    | Every test                                                                                                |

## The machine

Ubuntu 24.04 on a 64-bit Intel or AMD processor, with 16 GB of memory, 30 GB of disk free and `sudo`. A rented virtual
machine will do: it needs no graphics card or monitor, as Mesa draws on the processor. Every core shortens the suite, so
take 8 or more, with 2.5 GB of memory for each: the script starts no more tests at once than the memory holds.

```bash
sudo apt-get update
sudo apt-get install -y git xvfb mesa-vulkan-drivers libvulkan1 python3
```

Then get the source, install what the build needs and build it, as [BUILDING.md](../../BUILDING.md) says ("Compiling on
Linux").

## Running it

```bash
src/linux/test_with_game.sh                    # everything
src/linux/test_with_game.sh battles play       # only these
src/linux/test_with_game.sh --game <folder>    # with a game folder you have
```

Without `--game` it fetches the released game's own files (about 650 MB, none of the HD art) as the game's first start does,
each checked against the signed list, and deletes them at the end. A folder you give is copied first, and only read.

What each part said, and the pictures, are left in `linux-game-results` (`--out` names another folder). A part that fails
is named at the end, with its first failed checks above. To see how far the suite is:

```bash
grep -c '^\[ PROC \]' linux-game-results/suite.txt
```

On a machine without a graphics card, Mesa's processor-drawn OpenGL rounds two pictures its own way, and their tests fail by
it: "game: the campaign's screens are drawn by the graphics chip as by the CPU, CLASSIC" (one column of pixels beside the
tabs) and "game: the mission results screen matches the recorded frames" (one level of colour). Mesa's Vulkan can also
crash as a test's process ends, on a thread still compiling, after the test has passed: players never get it, as the game
turns a processor-drawn Vulkan down.

The released files hold more than the suite's own test folder does (the fan maps, the campaigns' pictures, the three intro
movies), so the tests that compare the main menu, the room and CHOOSE MAP with recorded frames or count its maps fail with
them, on every system. Any other failure is news.

The results have the game's texts and art in them. Look at them, then delete them: they don't go in the repository, in a
GitHub run or anywhere else public.
