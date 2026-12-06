# Crash Bandicoot web port by Bardock #

The original PlayStation *Crash Bandicoot* (1996), running in the browser.
It is built on [C1](#about-c1-the-decompilation), a decompilation of the game
in C, compiled to WebAssembly with Emscripten and drawn with WebGL. On top of
it the port adds a launcher, touch controls, gamepads, a virtual memory card,
an installable offline app and a set of gameplay mods.

**Play:** https://gabom88.github.io/crash-bandicoot-webport/\
**Repository:** https://github.com/gabom88/crash-bandicoot-webport

> An unofficial fan project. It contains no game data: you need your own copy
> of the game (NTSC-U disc, SCUS-94900). Crash Bandicoot and its characters
> belong to their owners.

<p align="center"><img src="doc/img/launcher-desktop.png" width="760" alt="The launcher on a computer"></p>
<p align="center">
  <img src="doc/img/launcher-phone.png" width="230" alt="The launcher on a phone">
  <img src="doc/img/launcher-mods.png" width="520" alt="Mods in the launcher">
</p>
<p align="center"><img src="doc/img/launcher-keys.png" width="520" alt="Keyboard and gamepads"></p>

## Contents ##

- [Loading the game](#loading-the-game)
- [Launcher](#launcher)
- [Controls](#controls)
- [While playing](#while-playing)
- [Mods](#mods)
- [Memory card](#memory-card)
- [Install as an app](#install-as-an-app)
- [Building](#building)
- [Publishing on GitHub Pages](#publishing-on-github-pages)
- [Project layout](#project-layout)
- [Credits](#credits)

## Loading the game ##

The game is kept inside the browser (IndexedDB) the first time and then
starts without loading again. Three ways to put it there:

1. **Download and play**: when the page is published with the game data in
   `docs/data/`, the game comes down in small parts (about 20 MB each). If the
   connection drops it carries on where it stopped, every part is checked
   (SHA-256), and the install can be retried or deleted and downloaded again.
2. **Your disc image**: choose the `.bin` (or `.iso`) of the NTSC-U disc;
   only the level files the game needs are copied.
3. **A game ZIP**: a smaller file with just the levels, handy for phones. It is
   made on a computer with the converter linked on the page
   (`tools/pack/make_c1_pack.py`).

Under *Advanced* you can also add loose `.NSF`/`.NSD` level files, save a
stored level file, remove the game, or delete everything and download again.
Nothing is uploaded anywhere.

## Launcher ##

Laid out after the [launcher-bardock](https://github.com/gabom88/launcher-gamepad)
template, in jungle greens:

- **Play**, with the state of the install and the number of saved games.
- **Game options**
  - *Skip the logo screens*: straight to the title screen.
  - *Start at*: start in any installed level, grouped by island (N. Sanity,
    Wumpa, Cortex) with each stage numbered as on the map, then bonus rounds,
    story scenes and the unused levels found on the disc (Stormy Ascent, Cave).
  - *Memory card*: backup, restore and delete.
  - *Mods* (below).
  - *Advanced*: debug panel, game data and game files.
- **Keyboard and gamepads**: change every key, including the pause menu key.
- Install help for iPhone and Android, and a notice when a new version is ready.

## Controls ##

| Action | Keyboard (default) | Gamepad |
| --- | --- | --- |
| Move | W A S D | D-pad / left stick |
| Jump (✕) | Space | ✕ / A |
| Spin (○) | M | ○ / B |
| □ (spin, or run with the mod) | N | □ / X |
| △ | B | △ / Y |
| Start | Enter | Start |
| Select | Backspace | Select |
| L1 / R1 / L2 / R2 | Q / E / 1 / 3 | shoulders |
| Pause menu | Esc | — |
| Debug panel | F2 | — |

Every key can be changed in *Keyboard and gamepads*. USB and Bluetooth
gamepads work as they are. On phones and tablets an on-screen controller
appears (D-pad or stick, face buttons, Start/Select); its buttons can be moved,
resized, made transparent or hidden, with vibration if the device has it.

## While playing ##

The pill button at the top (or Esc) opens the pause menu:

- **Picture**: *Fill* (the engine shows more of the scene at the sides, without
  stretching), *Stretch*, or the original *4:3*.
- **Resolution**: 1x (the PlayStation's own), 2x, 3x, 4x or Auto, with optional
  **antialiasing**.
- **Volume** up to 500%.
- **Adjust screen**: drag, pinch or use the mouse wheel to move and size the
  game; portrait and landscape keep their own setting. The game sits in a frame
  over a background of its own.
- Touch controls (auto / on / off) and their layout editor, fullscreen, the
  debug panel and the error report.
- **Back to the launcher**, after an arcade-style confirmation.

The title screen has an extra entry, *MORE GAMES*, and the port's credit is
drawn small inside the picture.

## Mods ##

Switched on in the launcher and kept in the browser. They live in
`web/mods.c`, called from small hooks in the engine, so the native build is
unchanged.

| Mod | What it does |
| --- | --- |
| **Infinite lives** | The life counter never drops below 4. |
| **Aku Aku from the start** | Crash begins each life, level and checkpoint with 1 or 2 masks. |
| **Run with □** | Holding Square makes Crash run 1.6x faster; a jump started while running keeps the speed. Square no longer spins; Circle still does. |
| **Double jump** | Press ✕ again in the air for a second jump, once per jump. |
| **Far view, no fog** | Draws farther and turns the fog off. |
| **Counters on screen** | Fruit, lives, boxes and masks always shown while playing. |

## Memory card ##

*Save Game* and *Load Game* on the title screen use a virtual memory card
with 15 slots, kept in the browser, with the game's own card icon. The
launcher can download a backup and restore it (also to move saves to another
device or address).

## Install as an app ##

The page is a PWA: add it to the home screen and it opens full screen and
works without a connection once installed. Its icon is taken from your own
game data (the memory card icon). A new version shows an *Update* notice.

- **iPhone / iPad (Safari)**: Share → *Add to Home Screen* → *Add*.
- **Android (Chrome)**: ⋮ → *Install app* → *Install*.

## Building ##

Needs [Emscripten](https://emscripten.org) (emsdk):

```bash
source ~/emsdk/emsdk_env.sh
bash web/build.sh
python3 -m http.server 8800 -d build-web/dist
```

Then open http://localhost:8800. Options: `DEBUG=0` for a smaller build
without debug data, `OPT`, `MIDI`, `OUT`. More in [doc/web.md](doc/web.md).

To offer *Download and play*, make the parts from your disc and put them in
`web/data/` before building:

```bash
python3 tools/pack/make_c1_pack.py "Crash Bandicoot (USA).bin"
python3 tools/pack/split_pack.py c1-pack.zip
```

## Publishing on GitHub Pages ##

Pages serves `docs/` from the `web-port` branch:

```bash
DEBUG=0 bash web/build.sh
cp -R build-web/dist/. docs/ && rm -f docs/c1.wasm.map
git add -A docs && git add -f docs/data docs/c1-pack-tool.zip
```

`docs/data/` holds the game data parts; keep the repository private if they
are there.

## Project layout ##

| Path | What |
| --- | --- |
| `src/` | The C1 decompilation (engine), with small `__EMSCRIPTEN__` hooks |
| `src/pc/gfx/gl.c` | WebGL renderer: resolution, antialiasing, wide view, credit |
| `src/pc/card.c` | Virtual memory card |
| `web/` | Page (launcher), touch controls, download, mods (`mods.c`), title menu entry (`menulink.c`), build script |
| `tools/pack/` | Disc → game ZIP, split into parts, app icons |
| `docs/` | Published build for GitHub Pages |
| `doc/web.md` | Technical notes on the web port |

## Credits ##

- Web port, launcher and mods: [Bardock](https://x.com/bardock_dev).
- Engine: the C1 decompilation (below) and its authors.
- Launcher template: [gabom88/launcher-gamepad](https://github.com/gabom88/launcher-gamepad).
- Crash Bandicoot © its owners. This project is not affiliated with them.

---

## About C1 (the decompilation) ##

This is a decompilation and native PC port of the game *Crash Bandicoot* in C.

The code is designed to compile for both PS1 and PC. At the moment only PC-specific code is working.

## Status ##

- **Code:** 100% ported
- **Functionality:** 95%

The game is mostly playable with only a small number of remaining [issues](doc/issues.md).

## Compiling ##

C1 uses **CMake (3.20+)** for its build system. The game engine strictly relies on 32-bit pointer layouts and arithmetic; **only 32-bit (x86 / i686 / Win32) target binaries are currently supported.**

### Linux (Ubuntu / Debian) ###

A 32-bit multilib toolchain is required on 64-bit hosts. Ensure a multilib compiler toolchain is installed:
```bash
sudo apt update
sudo apt install cmake build-essential gcc-multilib g++-multilib
```

Then simply build the project:
```bash
make
```

A wrapper `Makefile` is provided in the project root that automatically invokes CMake with the correct multiarch arguments and target configuration. By default, CMake will automatically query `dpkg` / `apt-get` during configuration to install all required packages.

### Windows (Visual Studio 2019 / 2022) ###

> C1 requires the **LLVM Clang-CL** toolchain (`clang-cl.exe`). **Building with standard MSVC (`cl.exe`) is currently unsupported.**

Ensure the **C++ Clang Compiler for Windows** component is installed via the Visual Studio Installer (under *Desktop development with C++*).

1. Open Visual Studio.
2. Select **Open a local folder** and choose the `c1` repository directory.
3. Visual Studio will automatically detect `CMakeLists.txt` and generate the project cache.
4. Select **Build All** (`Ctrl+Shift+B`).

When building with pre-compiled packages (`BUILD_DEPS=OFF`), CMake automatically downloads pre-compiled 32-bit binaries for SDL2 and FluidSynth into `deps/`. On post-build, all runtime DLLs (SDL2, FluidSynth, and its companion GLib/Intl libraries) are staged directly alongside `c1.exe` in the root project folder.

### Dependencies Summary ###
#### PC ####
- C11 and C++17 compilers (GCC, Clang, or Clang-CL; `cl.exe` unsupported)
- CMake 3.20 or newer
- OpenGL 2.0+
- SDL 2 (2.30.x)
- FluidSynth (2.3.x)
- Dear ImGui / cimgui (fetched and built automatically from source)

On Ubuntu/Debian, all dependencies can be pre-retrieved (as an optional step before running `make`):

- **64-bit:**
  ```bash
  sudo dpkg --add-architecture i386
  sudo apt update
  sudo apt install build-essential gcc-multilib g++-multilib libstdc++6:i386 libgl1-mesa-dev:i386 libsdl2-dev:i386 libfluidsynth-dev:i386
  ```
- **32-bit:**
  ```bash
  sudo apt install cmake build-essential libstdc++6 libgl1-mesa-dev libsdl2-dev libfluidsynth-dev
  ```

#### PS1 ####
*(Note: PS1 target build is currently non-functional)*
- Psy-Q SDK

### Build Options ###

The build system provides the following configuration toggles via CMake:

| Option | Default | Description |
| :--- | :--- | :--- |
| `BUILD_DEPS` | `OFF` | When `OFF`, searches locally or automatically downloads/installs pre-compiled libraries (APT multiarch on Linux, pre-compiled packages on Windows). When `ON`, fetches and compiles SDL2 and FluidSynth from source via FetchContent. |
| `BUILD_SHARED_LIBS` | `OFF` | When building dependencies from source (`BUILD_DEPS=ON`), controls whether dependencies are built as shared DLLs/SOs or static libraries. |

### Web (browser) ###

An Emscripten build that runs in the browser lives in `web/`:

```bash
web/build.sh
python3 -m http.server -d build-web/dist
```

See [doc/web.md](doc/web.md) for requirements, options and current status.

## Running ##

To run C1, ensure the asset files are present, then execute the binary from the root project directory:

- **Linux:** `./c1`
- **Windows:** `c1.exe`

Asset files (`.NSD` and `.NSF`) from a *Crash Bandicoot* PS1 game disc are required:
1. Locate the files in the `/S0`, `/S1`, `/S2`, and `/S3` directories on the game disc.
2. Copy all `.NSD` and `.NSF` files into the local `streams/` directory.
3. Rename all copied asset filenames from uppercase (`S00000%%.NS[F,D]`) to lowercase (`s00000%%.ns[f,d]`).

The game is hardcoded to boot into level `25` (title sequence and main menu screen(s)) by default. To select a different boot level, adjust `LID_BOOTLEVEL` in `src/common.h` and recompile.

## Controls ##

### Joystick

| Control         | Key                | Control         | Key                |
| :---            | :---               | :---            | :---               |
| **X**           | <kbd>Z</kbd>       | **L1**          | <kbd>A</kbd>       | 
| **Square**      | <kbd>X</kbd>       | **R1**          | <kbd>S</kbd>       | 
| **Circle**      | <kbd>C</kbd>       | **L2**          | <kbd>Q</kbd>       | 
| **Triangle**    | <kbd>V</kbd>       | **R2**          | <kbd>W</kbd>       |
| **D-Pad Up**    | <kbd>&#8593;</kbd> | **Start**       | <kbd>Enter</kbd>   |
| **D-Pad Down**  | <kbd>&#8595;</kbd> | **Select**      | <kbd>Space</kbd>   |
| **D-Pad Left**  | <kbd>&#8592;</kbd> |
| **D-Pad Right** | <kbd>&#8594;</kbd> |


### Other

| Control                               | Key            |
| :---                                  | :---           |
| **Toggle in-game GUI**                | <kbd>Esc</kbd> |
| **Toggle in-game GUI keyboard focus** | <kbd>Tab</kbd> |

## Structure ##
Project structure is listed below, including descriptions for each file.

Note that further documentation can be found in the `doc` directory.
```
.
├── doc                      # documentation
│   ├── changelog.md         # project changelog
│   ├── issues.md            # project issues
│   ├── coding.md            # project coding standards
│   ├── outline.md           # game outline
│   ├── funcs.md             # function descriptions
│   ├── files.md             # detailed file descriptions (incomplete)
│   └── memmap.xlsx          # memory map
├── src                      # source code
│   ├── formats              # entry [item] formats
│   │   ├── cvtx.h           # cvtx type entry item formats
│   │   ├── gool.h           # gool type entry item formats
│   │   ├── imag.h           # imag type entry item formats
│   │   ├── inst.h           # inst type entry item formats
│   │   ├── ipal.h           # ipal type entry item formats
│   │   ├── mdat.h           # mdat type entry item formats
│   │   ├── pbak.h           # pbak type entry item formats
│   │   ├── slst.h           # slst type entry item formats
│   │   ├── svtx.h           # svtx type entry item formats
│   │   ├── tgeo.h           # tgeo type entry item formats
│   │   ├── wgeo.h           # wgeo type entry item formats
│   │   └── zdat.h           # zdat type entry item formats
│   ├── pc                   # pc-specific code (non-inline)
│   │   ├── gfx              # pc graphics
│   │   │   ├── gl.c,h       # OpenGL backend (2D primitive rasterization)
│   │   │   ├── tex.c,h      # texture cache
│   │   │   └── pcgfx.h      # graphics primitives
│   │   │── sound            # pc sound
│   │   │   ├── audio.c,h    # audio/sfx backend
│   │   │   ├── midi.c,h     # midi backend
│   │   │   ├── util.c,h     # utility functions for SEQ/VAB conversion
│   │   │   └── formats      # audio and midi formats
│   │   │       ├── psx.h    # psx SEP, SEQ, VAB, and VAG formats
│   │   │       ├── sf2.h    # soundfont (sf2) format
│   │   │       └── smf.h    # standard midi format
│   │   │── init.c,h         # pc-specific initialization (incl. SDL)
│   │   │── math.c,h         # fixed point implementations of math functions
│   │   │── pad.c,h          # joypad emulation
│   │   └── time.c,h         # tick counter
│   ├── psx                  # psx-specific code (non-inline)
│   │   ├── card.c,h         # memory card
│   │   ├── cdr.c,h          # cd-rom
│   │   ├── gpu.c,h          # gpu interface (2D primitive rasterization)
│   │   ├── init.c,h         # psx-specific initialization
│   │   ├── r3000a.s         # r3000a assembly code; includes all functions from the game that were originally written in assembly
│   │   ├── r3000a.c         # c equivalents of the code in r3000a.s; here for sake of readability
│   │   └── r3000a.h         # header for r3000a.s and r3000a.c
│   ├── common.h             # common includes, macros, and codes
│   ├── geom.h               # geometric primitives (point, vector, angle, rect, matrix etc.)
│   ├── globals.h            # GOOL globals
│   ├── audio.c,h            # audio engine
│   ├── cam.c,h              # camera engine
│   ├── gfx.c,h              # upper-level graphics code
│   ├── gool.c,h             # GOOL object engine
│   ├── level.c,h            # level state and zone functions
│   ├── main.c,h             # main function and game loop
│   ├── math.c,h             # misc math functions
│   ├── midi.c,h             # midi/seq engine
│   ├── misc.c,h             # per-frame updates for world shader parameters
│   ├── ns.c,h               # paging/entry subsystem
│   ├── pad.c,h              # joypad interface
│   ├── pbak.c,h             # demo playback
│   ├── slst.c,h             # polygon id sort lists
│   ├── solid.c,h            # solidity and collision detection and movement limiting
│   ├── title.c,h            # handles title screen loading, transition between title states, and drawing of title card backdrops
│   ├── util                 # utilities
│   │   ├── list.c,h         # generic linked list
│   │   └── tree.c,h         # generic tree
│   └── ext                  # extensions to original game code
│       ├── lib              # libraries
│       │   ├── gui.c        # minimal GUI library ([c]imgui thin wrapper)
│       │   ├── refl.c       # minimal type reflection library
│       │   └── cimgui       # cimgui and imgui
│       ├── gui.c,h          # in-game GUI
│       ├── refl.c,h         # game-specific type metadata
│       └── disgool.c,h      # GOOL disassembler
├── streams                  # game assets (.NSD/.NSF files)
├── CMakeLists.txt           # CMake build script
├── CMakeSettings.json       # Visual Studio CMake presets
├── Makefile                 # project makefile
└── README.md                # project overview; this file
```
