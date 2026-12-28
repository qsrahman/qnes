# qnes

A Nintendo Entertainment System emulator in C++17. The CPU is the cycle-stepped Ricoh 2A03 core of the
sibling `mos65xx` library (`../mos65xx`, with `decimal_disabled` set); everything else is written
here.

The window frontend (`qnes`) uses wxWidgets (optional, built only when found; `-DQNES_BUILD_FRONTEND=OFF`
skips it) and plays sound through miniaudio. Games on NROM, MMC1, MMC3 (and the mapper 74 and 191
variants), UxROM, CNROM, AxROM, Color Dreams (11), BNROM (34), GxROM, Camerica (71), NINA-03/06 (79), Jaleco JF-11/14 (140), Sachen SA-008-A (148) and UxROM Crazy Climber (180) boards run, from iNES or NES 2.0 files. `PLAN.md` lists the
steps and what is not modeled; `AGENTS.md` says how work on it is done; `ONBOARDING.md` walks through
the code.

## Build

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build
```

The mos65xx checkout is found at `../mos65xx`; point `-DQNES_M6502_DIR=<path>` elsewhere if it lives
somewhere else. To also compare the CPU with nestest, configure with
`-DQNES_NESTEST_ROM=<nestest.nes> -DQNES_NESTEST_LOG=<nestest.log>`; the test is skipped without
them. `-DQNES_BLARGG_DIR=<dir>` adds one CTest test for each blargg `.nes` ROM in a directory, and `-DQNES_BLARGG_PAL_DIR=<dir>` the same for blargg's PAL builds, run as a PAL console. A ROM that reports on its screen instead of at `$6000` is read from the screen. The
default build needs no network and no libraries beyond a C and a C++ compiler (the CPU library is C).

For strict warnings (as errors) and sanitizers, use a separate build tree. `M6502_SANITIZE` is the CPU
library's option; its flags reach qnes too:

```sh
cmake -S . -B build-check -DCMAKE_BUILD_TYPE=Debug -DQNES_STRICT_WARNINGS=ON -DM6502_SANITIZE=ON
cmake --build build-check
ctest --test-dir build-check --output-on-failure
```

`.github/workflows/ci.yml` does the same on GCC, Clang, Apple clang and MSVC (strict warnings, the
unit tests), under AddressSanitizer and UBSan on GCC, Clang and Apple clang, and builds the window
on a Mac. It checks out `mos65xx` from the same owner next to this repository; the ROM suites are
not run there, as the ROMs are not in either repository.

`qnes` opens a window: File > Open a ROM, drop a file on it, or give the ROM on the command line (on
macOS run the bundle, `open build/frontend/qnes.app --args game.nes`). Controller 1 is the arrow
keys, `X` (A), `Z` (B), Return (Start) and Backspace (Select). Help > Controls (F1) lists the keys
and shortcuts: pause, reset, state slots (F5 saves, F7 loads), screenshots, volume, window size and
full screen. A game with battery RAM keeps a `.sav` beside the ROM.

`qnes_dump` runs a ROM and writes a frame as an image, the way to see what is drawn so far:

```sh
build/qnes_dump game.nes 120 out.ppm   # the picture after 120 frames, as a binary PPM
build/qnes_dump --region pal game.nes 120 out.ppm   # as a PAL console (else the ROM's own timing)
```

Without `--region` an NES 2.0 ROM runs in the region its header names (NTSC for an iNES one, and for
"multiple-region"); a ROM of Dendy timing, which is not run, needs one. The window has the same
choice under Machine > Region.
