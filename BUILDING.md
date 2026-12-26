# Building MechCommander Redux HD


## Requirements

- **Windows:** **Visual Studio 2026** (Community, Professional or Enterprise) with the **Desktop development with C++**
  workload, which includes the v145 toolset and the Windows SDK. SDL3 and every other library are in the repository and
  built with the solution, so nothing else needs installing.
- **Mac:** Xcode 16.3 or later, CMake, glslang and SPIRV-Cross.
- **Linux:** GCC 14 or later, CMake, Ninja, NASM, glslang and SDL's development packages (below).

## Compiling on Windows

Open `src/MCRedux.slnx` in Visual Studio 2026, select the `x64` platform and either the `Debug` or `Release`
configuration, then build the solution.

From a Developer Command Prompt:

```
msbuild src\MCRedux.slnx -p:Configuration=Release -p:Platform=x64 -m
```

The output goes to `src/build/bin/x64/<Configuration>/`:

| File           | Purpose                      |
|----------------|------------------------------|
| `MCRedux.exe`  | The game                     |
| `MCEditor.exe` | The Mission Editor           |
| `mc_tests.exe` | The test suite               |
| `SDL3.dll`     | SDL3 runtime                 |

## Compiling on macOS

The game and the test suite build for Macs with Apple silicon; the game runs on macOS 14 or later (the Mission Editor
is Windows only). The GPU renderer runs on Metal: the build compiles the HLSL shaders with glslang (dxc has no macOS
build) and translates them to Metal's shading language with SPIRV-Cross.

```
xcode-select --install
brew install cmake glslang spirv-cross
cmake -S src/mac -B src/mac/build
cmake --build src/mac/build --parallel "$(sysctl -n hw.ncpu)"
```

The output goes to `src/mac/build/`: `MechCommander Redux.app` (the game: open it, or run
`"MechCommander Redux.app/Contents/MacOS/MechCommander Redux" --data <your MechCommander Gold folder>`) and `mc_tests`
(the test suite). The source lists come from the Visual Studio projects, so a file added to them builds on macOS too.

## Compiling on Linux

The game, the map editor's command (`--map`, without its window) and the test suite build for 64-bit Intel and AMD PCs.
The GPU renderer runs on Vulkan, and glslang compiles the HLSL shaders. On Ubuntu 24.04:

```
sudo apt-get install g++-14 cmake ninja-build nasm glslang-tools pkg-config libwayland-dev libdecor-0-dev libegl-dev \
  libxkbcommon-dev libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev libxi-dev libxss-dev libxtst-dev \
  libpipewire-0.3-dev libpulse-dev libasound2-dev libdbus-1-dev libibus-1.0-dev libudev-dev
cmake -S src/linux -B src/linux/build -G Ninja -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14
cmake --build src/linux/build
src/linux/build/mc_tests --jobs "$(nproc)"
```

The output goes to `src/linux/build/`: `MCRedux` (the game), `MCEditor` (the map editor's command), the menus' files in
`ui`, and `mc_tests`. Without `--game <your MechCommander Gold folder>` the suite skips the tests that need the game;
[TESTING.md](src/linux/TESTING.md) says how to run them all.
SDL leaves out, without an error, the window and sound systems whose packages are missing.

`src/linux/appimage.sh src/linux/build <output>.AppImage` packs the game as one file. It downloads the AppImage
project's packing tool and starter, and checks them. It needs PowerShell too. Built on Ubuntu 24.04, the file starts
with glibc 2.38 or later; the script stops at a build that needs a newer one.
[INSTALL-Linux.txt](src/docs/INSTALL-Linux.txt) says how to play from that file.

## Version Numbers

The version (`major.minor.release.build`) is `version.json`'s first three parts with the branch's count of commits as
the build (`git rev-list --count HEAD`), the same on Windows, the Mac and Linux, and the game shows it as
`0.8.1 (1879)`. Outside a git checkout the build still works but reports build 0, and a shallow clone counts only the
commits it has.
To start a new version, edit `version.json`; the build number keeps rising, which the updaters need (they install only
a higher build).

## Releases

Each release's Mac package and Windows setup are on
[the Releases page](https://github.com/mazzarin/MechCommanderReduxHD/releases), and its game files on Redux HD's
downloads host. The game updates itself from there: on Windows by running the new setup or putting the new program in
place, on the Mac through [Sparkle](https://sparkle-project.org). Updates are signed with keys kept off the repository.
A branch's commits are checked on Windows by running `.github/workflows/windows.yml` on it by hand, or by pushing them
to a `windows-*` branch, which builds and tests the game there. Each push of the fork's HD runs it too, and its build
is the one a new `windows-*` branch starts from. Pushing them to a `linux-*` branch builds and tests the game on Linux
(`.github/workflows/linux.yml`).

## Contributing

Bug reports and pull requests are welcome here. A fix to the game itself, rather than to what Redux HD adds, belongs in
[MechCommander Redux](https://github.com/RevenantBob/MechCommanderRedux) too, so that every build of the game gets it;
its pull request template and checks apply. [CHANGES.md](CHANGES.md) lists a fix of the original's bugs as `OB-nnn`.

## Technologies

- **C++23** (MSVC `/std:c++latest`), built with **MSBuild / Visual Studio 2026** (toolset v145) on Windows and **CMake**
  with Xcode on the Mac and GCC on Linux
- **SDL3** for windowing, input, audio and timing
- **SDL3's GPU renderer** (Vulkan where available, Metal on the Mac) to draw the game, the HD art, the light and the
  weather
- **TCP/UDP sockets** in place of DirectPlay for multiplayer
- A built-in **Smacker** video decoder for the original movies, and **dav1d** for the HD ones (AV1)
- **RmlUi** and **FreeType** for the remade menus
- **mimalloc**, the game's memory allocator
- The HD pack: **libdeflate** (its archives), **bc7enc_rdo** (its textures), **dr_flac** (its sound) and **xxHash**
- Updates: **Sparkle** (the Mac app), **libsodium** (signatures and hashes), **JSON for Modern C++**, **miniz**'s zip
  reader and **HDiffPatch**'s patcher, over the systems' own HTTPS (NSURLSession, WinHTTP) and **curl** on Linux
- The Mission Editor: **MFC** (linked statically), as the original editor used, **SQLite** for its mission database in
  place of Microsoft Jet/DAO, and **miniz** to unpack its files from the CD's InstallShield setup

## Project Layout

| Path                          | Contents                                                           |
|-------------------------------|--------------------------------------------------------------------|
| `src/lib/MCCore/`             | The reconstructed game, with folders mirroring the original source |
| `src/lib/MCCore/platform/`    | The SDL3 platform layer (display, input, audio, files, network)    |
| `src/apps/MCRedux/`           | The game executable and the test suite                             |
| `src/apps/MCEditor/`          | The Mission Editor                                                 |
| `src/res/ui/`                 | The remade menus' screens, styles and art                          |
| `src/mac/`                    | The macOS build (CMake) and its shader translator                  |
| `src/linux/`                  | The Linux build (CMake) and the script that packs its AppImage     |
| `src/cmake/`                  | What the Mac's and Linux's builds share: the source lists, the     |
|                               | libraries, the map editor's core and the version                   |
| `src/installer/windows/`      | The Windows setup                                                  |
| `src/lib/`                    | The libraries above, each in a folder named with its version       |
| `HD_AUDIO.md`                 | The HD audio pack's layout, for pack makers                        |
