# qnes

A Nintendo Entertainment System emulator in C++17. The CPU is the cycle-stepped Ricoh 2A03 core of the
sibling `mos65xx` library (`../mos65xx`, with `decimal_disabled` set); everything else is written
here.

The window frontend (`qnes`) uses wxWidgets (optional, built only when found; `-DQNES_BUILD_FRONTEND=OFF`
skips it). Status: the CPU, PPU
timing and registers, the picture (background, sprites, colors) and NROM, MMC1, MMC3, UxROM, CNROM and AxROM cartridges work and
are tested; there is a window with keyboard input and OAM DMA, so those games play, without sound (the APU's frame counter and four of its five channels are built; there is no mixer or audio output yet). `PLAN.md` lists
the steps and where they stand; `AGENTS.md` says how work on it is done.

## Build

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build
```

The mos65xx checkout is found at `../mos65xx`; point `-DQNES_M6502_DIR=<path>` elsewhere if it lives
somewhere else. To also compare the CPU with nestest, configure with
`-DQNES_NESTEST_ROM=<nestest.nes> -DQNES_NESTEST_LOG=<nestest.log>`; the test is skipped without
them. `-DQNES_BLARGG_DIR=<dir>` adds one CTest test for each blargg `.nes` ROM in a directory (the
`ppu_vbl_nmi` singles, for now). The default build needs no network and no libraries beyond a C and a C++ compiler (the CPU
library is C).

`qnes` opens a window: File > Open a ROM, or give it on the command line (on macOS run the
bundle, `open build/frontend/qnes.app --args game.nes`). It draws the picture at the largest whole
scale that fits. Controller 1 is the arrow keys, `X` (A), `Z` (B), Return (Start) and Backspace
(Select); Machine has Pause (Ctrl/Cmd+P) and Reset (R), and Size picks 1x to 4x (Ctrl/Cmd+1 to 4). Help > Controls (F1) lists all of it.

`qnes_dump` runs a ROM and writes a frame as an image, the way to see what is drawn so far:

```sh
build/qnes_dump game.nes 120 out.ppm   # the picture after 120 frames, as a binary PPM
```
