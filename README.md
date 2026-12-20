# FlipNES for the Nintendo 3DS (`.3dsx`)

A port of the FlipNES front end to 3DS homebrew. The **emulation core is the same code as the Windows build** (`src/nes_core.cpp` and
the `.inl` files, unchanged); only `src/ctr/` is new:

| File | What it does |
|---|---|
| `src/ctr/main.cpp` | start-up, file browser, menu, settings, battery saves / save states, the frame loop |
| `src/ctr/video.cpp` | NES picture → top screen (RGB565, the 3DS's rotated framebuffer), three sizes, optional overscan crop |
| `src/ctr/audio.cpp` | mono sound through the DSP (ndsp) with a small queue that keeps sound in step with the screen |
| `Makefile.3ds` | devkitPro build |

## Building

1. Install devkitPro and its 3DS tools: <https://devkitpro.org/wiki/Getting_Started>, then `sudo dkp-pacman -S --needed 3ds-dev`.
2. In this folder: `make -f Makefile.3ds`. Result: `FlipNES3DS.3dsx`.

No toolchain? Push the folder to GitHub: `.github/workflows/build-3ds.yml` builds the `.3dsx` with the official `devkitpro/devkitarm`
image and uploads it as an artifact.

## Installing and using it

* Copy `FlipNES3DS.3dsx` to `sdmc:/3ds/` and start it from the Homebrew Launcher.
* Put games in `sdmc:/3ds/flipnes/roms/` (the first run creates the folders). `.nes`, `.unf`, `.fds`, `.nesanim` and `.studybox` are listed.
* Sound needs the DSP firmware (`sdmc:/3ds/dspfirm.cdc`, dump it with the DSP1 homebrew). Without it the emulator runs silently.
* FDS disks need `disksys.rom`, Study Box tapes need `StudyBox.bin`. Pick the file once in the browser (it is remembered) or copy it to `sdmc:/3ds/flipnes/`.

| Button | Action |
|---|---|
| D-pad / Circle Pad, A, B, Select, Start | the NES controller (player 1) |
| X (hold) | fast forward |
| L / R | quick save / quick load (current state slot) |
| Touch the bottom screen | menu |

The menu has: load game, reset, power cycle, save / load state (4 slots), screen size (1:1, 4:3, fill), overscan crop, palette, region
(NTSC / PAL), sound on/off, volume. Settings are kept in `sdmc:/3ds/flipnes/config.ini`; battery saves in `saves/`, states in `states/`.

## Speed: read this first

The core is a dot-accurate, line-by-line port of the JavaScript emulator, and that accuracy is what costs time. On a desktop CPU
(Xeon 2.8 GHz) it runs a simple test ROM at about 370 frames per second, roughly 6x real time, and the PPU's per-dot loop is ~70 % of that.
A 3DS is far slower than that: **expect it to run below full speed, especially on an Old 3DS** (the app turns on the New 3DS 804 MHz mode
automatically). This could not be measured here, so treat it as a warning rather than a number. If it is too slow in practice, the real fix is
a faster PPU path in the core (scanline-based rendering for games that don't need dot accuracy), not front-end tweaks.

## What is not in the 3DS version

Cheats, hex / PPU / tile viewers, the assembler, movies (TAS), rewind, screenshots / GIFs, the capture-card filters, MIDI output, the
animation and tape converters, `.zip` loading, player 2, Vs. System coin / DIP controls, saving an edited FDS disk. The core supports most of
these; they just have no 3DS front end yet.

## How it was checked

No devkitARM was available where this port was written, so **the `.3dsx` has never been built or run on a console or emulator.** What was done:

* Every 3DS source file (and the whole core) compiles for ARM11 (`-march=armv6k -mfloat-abi=hard -mtp=soft`) against the real libctru
  headers, with no warnings in `src/ctr/` under `-Wall -Wextra`. Every symbol the front end uses from outside libc is a libctru function.
* `tests/ctr_video.cpp` checks all 576,000 pixel positions of the blitter across every size / overscan mode, including the rotated layout.
* `tests/ctr_audio.cpp` runs the real `audio.cpp` against a mock DSP at refresh rates from 59.5 to 60 Hz, NTSC and PAL, and requires zero
  underruns from the first frame. (CI runs both tests: job `host-test`.)

Not checked: the actual link step, the file browser and menu on screen, input, real DSP behaviour, and real speed. Expect to find a few
rough edges the first time it runs on hardware.
