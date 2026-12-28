# qnes — Incremental Build Plan

## Purpose

Review-sized steps and test gates for building an NTSC NES emulator on the `mos65xx` CPU core. Follow
`AGENTS.md` for workflow. A turn adds one idea small enough to read in one sitting; split a step
further before implementing if it grows.

Scope: NTSC NES/Famicom, iNES and NES 2.0 cartridges, controllers, video, audio, the common
mappers. PAL is step 10. Out of scope until the end: Dendy, Famicom Disk System, VS System, expansion audio, netplay.

## Status

Every step is done (2026-12-25) but 9.7.3 (vsync). `qnes_core` and `qnes_tests` (465 tests) build with strict warnings
and pass, also under ASan and UBSan. With the optional files (`QNES_NESTEST_ROM` and `_LOG`,
`QNES_BLARGG_DIR`; kept outside the repository) the nestest log matches over all 8,991 instructions,
cycle counts and the PPU column included, and the blargg `ppu_vbl_nmi` ROMs all pass. In: the CPU
glue, the PPU (timing, registers, background, sprites, colors), the APU with its mixer, OAM and DMC
DMA, controllers, boards 0, 1, 2, 3, 4, 7, 11, 34, 66, 71, 74, 79, 140, 148, 180 and 191, battery RAM, save states, debugger hooks and
CI. The tools are `qnes_dump`, to write a frame as a PPM, and `qnes`, the window, with sound, state
slots, resume and screenshots. What is not modeled or not settled is under Open decisions;
`.github/workflows/ci.yml` has never run, as neither repository has a remote. `ONBOARDING.md` walks
through what exists.

## Steps

Order of work: phase 6.1 comes before 5.1, then 6.2 (the window, controllers, its keys), then 5.2 and
the rest; the numbers stay as they are.

### 0. Foundation

- [x] **0.1 — Build skeleton:** Add a `qnes_core` static library and a `qnes_tests` executable
  registered with CTest, linked to `m6502`, and the `src/` and `tests/` layout. No emulation yet.
  **Gate:** Clean configure and build with strict warnings; CTest passes offline.
- [x] **0.2 — CPU on a flat bus:** Create the CPU as a 2A03 (`decimal_disabled`) against 64 KB of
  RAM and run a tiny program. Establishes the bus callback shape used by every later step.
  **Gate:** A test runs a program and checks registers and the cycle count.

### 1. Cartridge and the CPU's memory map

- [x] **1.1 — iNES loader:** Parse the header (mapper, PRG/CHR sizes, mirroring, battery, trainer),
  validate sizes, and return PRG and CHR; reject truncated or malformed images with an error.
  **Gate:** Tests on hand-built headers, valid and malformed. No ROM files needed.
- [x] **1.2 — NROM (mapper 0):** CPU-side PRG mapping (16 KB mirrored, 32 KB) and PPU-side CHR
  ROM/RAM with fixed mirroring, behind a mapper interface that later mappers also use.
  **Gate:** Tests on mapped reads and writes, including the 16 KB mirror.
- [x] **1.3 — CPU bus:** The memory map: 2 KB RAM mirrored to `$1FFF`, placeholder PPU and APU
  register windows, cartridge from `$4020`. Open-bus reads return the last value on the data bus.
  **Gate:** Mirroring and open-bus tests.

### 2. CPU validation

- [x] **2.1 — nestest harness:** A runner that starts nestest at `$C000` with the documented initial
  state and compares each instruction's registers and cycle count with the published log.
  **Gate:** The whole log matches (optional test; needs `QNES_NESTEST_ROM` and `QNES_NESTEST_LOG`;
  ask before downloading).
- [x] **2.2 — Console cycle counter:** One master clock that ticks the CPU, and counts PPU dots (3
  per CPU cycle) for the later steps. **Gate:** A test steps a known program and checks the dot count.

### 3. PPU timing and registers

- [x] **3.1 — Frame timing:** 341 dots by 262 scanlines, the odd-frame skipped dot, vblank set at
  scanline 241 dot 1 and cleared on the pre-render line. **Gate:** Tests on the exact dot of each
  event over two frames.
- [x] **3.2 — `$2000/$2001/$2002`:** Control and mask registers, the status read that clears vblank
  and the write toggle. **Gate:** Register tests, including the read-clears-vblank race.
- [x] **3.3 — NMI:** NMI from vblank and the enable bit through the CPU's NMI line, including
  enabling NMI during vblank and the read-suppression case. **Gate:** Tests that check the cycle at
  which the CPU enters the handler; blargg `ppu_vbl_nmi` as the optional external gate.
- [x] **3.4 — `$2003/$2004` and OAM, `$2005/$2006/$2007`:** Address latches, the shared `t`/`v`
  registers, the read buffer, increment by 1 or 32, palette mirroring. **Gate:** Tests on
  latch/buffer behavior and palette mirrors.
- [x] **3.5 — Nametable mirroring:** Horizontal, vertical, single-screen and four-screen by cartridge.
  **Gate:** Tests that write through one nametable and read the mirrored one.

### 4. Video

- [x] **4.1 — Background rendering:** Tile fetches, shifters, attribute bytes, fine X scroll and
  the `v` increments at the correct dots. **Gate:** A rendered frame from a hand-made CHR and
  nametable matches an expected pixel pattern.
- [x] **4.2 — Scrolling edge cases:** Mid-frame `$2005/$2006` writes, the left-edge mask,
  rendering disabled. **Gate:** Tests on `v`/`t` after documented write sequences.
- [x] **4.3 — Sprites:** Secondary OAM evaluation, 8×8 and 8×16 sprites, flipping, priority,
  sprite 0 hit, the eight-sprite overflow flag with its hardware bug. **Gate:** Sprite 0 hit timing
  test and a rendered frame; blargg `sprite_hit_tests` as the optional external gate.
- [x] **4.4 — Palette and output:** The 64-color palette to RGB, emphasis bits, greyscale; a frame
  buffer owned by the caller. **Gate:** Palette tests.
- [x] **4.5 — Image dump runner:** A frontend that runs N frames of a ROM and writes the last one as
  a PPM. The first way to see a game. **Gate:** Run a ROM, inspect the image by eye.

### 5. DMA, input and interrupts

- [x] **5.1 — Controllers:** The `$4016/$4017` shift registers, strobe, open-bus upper bits.
  **Gate:** Strobe and read-out tests.
- [x] **5.2 — OAM DMA:** `$4014` halts the CPU for 513 or 514 cycles through RDY and copies a page
  to OAM, starting on the right cycle parity. **Gate:** A cycle-count test for both parities.
- [x] **5.3 — IRQ line:** The CPU's IRQ line is the OR of all sources, recomputed every cycle.
  **Gate:** A test with a fake source that raises and clears it.

### 6. Interactive frontend

- [x] **6.1 — wxWidgets window:** An optional target in `frontend/` (`find_package(wxWidgets
  COMPONENTS core base)`, skipped with a message when wxWidgets is absent; 3.4.0 is installed on the
  development machine). A frame with a panel that draws the caller-owned frame buffer, scaled with
  nearest-neighbor, driven at 60 Hz by a timer, and a File > Open for a ROM.
  **Gate:** The frontend opens and displays a ROM's frames; the default build is unchanged.
- [x] **6.2 — Input and menus:** Keyboard-to-controller mapping (key down and up events, not text
  input), pause/reset/quit, and a window-size choice. **Gate:** Keys drive the controller state a
  test ROM reads back.

### 7. Audio

- [x] **7.1 — APU frame counter and length/envelope units; pulse channels.**
  **Gate:** Register and sequencing tests.
- [x] **7.2 — Triangle and noise.** **Gate:** Output sequence tests.
- [x] **7.3 — DMC and its DMA** (cycle stealing through RDY, including its interaction with
  controller and PPU reads). **Gate:** Sample-fetch timing tests; blargg `dmc_dma_during_read4` as
  the optional external gate.
- [x] **7.4 — Mixer and resampling** to the caller's sample rate; frame counter IRQ (done in 7.1).
  **Gate:** Mixer tests; blargg `apu_test` as the optional external gate.
- [x] **7.5 — Audio in the frontend:** wxWidgets cannot stream audio (`wxSound` plays short WAV
  clips), so the frontend plays through miniaudio (decided; public domain or MIT-0). Add its single
  header under `frontend/third_party/` with its license text, after the user approves the download
  (name the file, source and size). Open a playback device with a data callback that only drains a
  lock-free sample ring (`ma_pcm_rb`); the emulation thread fills the ring and never runs in the
  callback. The core stays unaware of miniaudio and only fills a sample buffer.
  **Gate:** Sound plays without underruns on a test ROM; the default build still has no dependency
  beyond the compilers, and the frontend builds without miniaudio's backends being needed at link time
  beyond the platform's own audio frameworks.

### 8. Mappers

- [x] **8.1 — UxROM (2), CNROM (3), AxROM (7).** `make_mapper` picks the board by number. No
  bus conflicts, bank numbers wrap, bank 0 at reset: the wiki gives none of the last two and no
  default for mapper 3's conflicts (see Open decisions).
- [x] **8.2 — MMC1 (1):** serial writes, mirroring and bank modes, PRG RAM.
- [x] **8.3 — MMC3 (4):** bank registers, the scanline IRQ counter driven by PPU A12, PRG RAM.
  **Gate for each:** Unit tests on bank selection, plus a mapper test ROM where one exists
  (optional, external).
- [x] **8.4 — Battery RAM persistence** through caller-supplied load and save of the bytes. Only
  `Mmc1` has any yet (MMC3 and NROM with a battery would add theirs); the window keeps `game.sav`.
- [x] **8.5 — More boards.** `make_mapper` refuses any mapper but 0, 1, 2, 3, 4, 7, 11, 34, 66, 71, 74, 79, 140, 148, 180 and 191, and
  the window says "uses mapper N, or a size of one, that qnes does not run yet". A new board is a line
  in the table in `mapper.cpp` (the window and `qnes_dump` take the names and the list of numbers from
  there), uses the helpers of `board.h`, and needs its own `state` function (step 9.3), tests, and
  `ONBOARDING.md` updated in the same change. All 33 ROMs in `roms/` load.
  - **Mapper 66 (GxROM):** `Gxrom` in `discrete.h`, from the wiki's GxROM page: the register `xxPP xxCC`
    at `$8000`-`$FFFF`, bits 4-5 a 32 KB PRG bank and bits 0-1 an 8 KB CHR ROM bank, mirroring fixed
    by the header, no RAM. Bus conflicts are not modeled (Open decisions). Three games show their
    title screens or demo. Not run: a long play.
  - **Mapper 148 (Sachen SA-008-A, Tengen 800008):** `Sa008a` in `discrete.h`, from the wiki's
    iNES Mapper 148 page: the register `.... PCCC` at `$8000`-`$FFFF`, bit 3 a 32 KB PRG bank and
    bits 0-2 an 8 KB CHR ROM bank, with bus conflicts (the page says so, so unlike mapper 66 they are
    modeled). The page says the SA-008-A decodes with `$E000` and the others with `$8000`; the whole
    range is taken. It does not give mirroring (the header) or PRG RAM (none). No 148 ROM was run:
    only unit, state and sanitizer tests.
  - **Mappers 11, 34 (BNROM), 71, 79, 140 and 180:** classes in `discrete.h` from the wiki's pages
    (`Color_Dreams`, `INES_Mapper_034`, `INES_Mapper_071`, `INES_Mapper_079`, `INES_Mapper_140`,
    `INES_Mapper_180`), after reading jsnes and fogleman/nes only to learn which boards were missing
    (nothing was copied from them). `Board::write_low_register` is new, for the registers below
    `$8000` of 79 (`(address & $E100) == $4100`) and 140 (`$6000`-`$7FFF`). Chosen where the pages
    leave it open: mirroring from the header (11, 34, 79, 140, 180) and, for 71 with submapper 1, bit 4
    of `$8000`-`$9FFF` with 0 the first nametable; bus conflicts on submapper 2 only for 11 and 34
    (the page: some prototypes break with them, and no default), none for 71, 79 and 140, always for
    180 (the page lists them as the board's, as for 148). Refused: mapper 34's NINA-001 (submapper 1,
    or CHR ROM over 8 KB), whose registers are over PRG RAM. No ROM of these boards was run: unit,
    state and sanitizer tests only.
  - **Mappers 74 and 191:** `Mmc3` with a rule for which CHR bank numbers are RAM
    (`Mmc3::chr_ram_page`). From the wiki: 74 (Waixing) redirects 1 KB CHR banks 8 and 9 to 2 KB of CHR
    RAM; 191 (Xianfeng) puts a 2 KB CHR RAM where the MMC3's CHR A17 is set, which with its 128 KB of
    CHR ROM is any bank number with bit 7 set. The pages do not say how a number maps onto the RAM,
    whether it is battery-backed, or the header's RAM size. Chosen: the low bit of a 191 number picks
    the 1 KB page; the RAM is not saved; the header needs nothing. The one 191 ROM supports the
    choice: with no RAM its menu glyphs are garbage, with `bank & 3` its bottom labels disappear, and
    `& 1` draws them. Mapper 191's 256 KB form (submapper 1, an outer register at `$90AA`) is not
    modeled, and such an image is refused. The 74 ROM plays its cutscene and, run headless, a match;
    the 191 one gets past its credits to the game and its item menu. Not run: a long play of either,
    or a 256 KB 191 image.
  - Other boards (MMC2 and 4, MMC5, the Konami VRC family and so on) have no ROM here to test with and
    are not listed.

### 9. Accuracy and tooling

- [x] **9.1 — CPU timing suites:** blargg `cpu_interrupts_v2`, `cpu_dummy_reads`, `instr_test-v5`,
  `instr_timing`. A failure here may be a CPU-core finding: report it, do not patch `../mos65xx`.
  `instr_test-v5` (`official_only` and `all_instrs`), `instr_timing` and `cpu_interrupts_v2` (all
  five) pass under `qnes_blargg`; `cpu_dummy_reads` shows "Passed" on screen (a CNROM ROM with no RAM
  at `$6000`, so the runner cannot read it; checked with `qnes_dump`). The ROMs are outside the repo
  (some were downloaded, with the user's approval, from christopherpow/nes-test-roms into
  `../nes-test-roms/`). Two findings, both in the console and not the CPU core: the LXA magic and the
  IRQ line's one-cycle delay (Open decisions). Nothing in `../mos65xx` was changed.
- [x] **9.2 — PPU timing suites:** blargg `ppu_vbl_nmi`, `ppu_open_bus`, `oam_read`, `oam_stress`. All
  pass under `qnes_blargg` (`10-even_odd_timing` since the skip sees `$2001` 3 dots late; Open
  decisions). `ppu_open_bus` failed its test 3 until the PPU's I/O latch decayed (the one finding, in
  `Ppu`): the decay is 600 ms, the ROM readme's figure, and the real value varies by console and
  temperature.
- [x] **9.3 — Save states** using the CPU's snapshot API plus the rest of the console:
  `Console::save_state` and `load_state` (ONBOARDING, Save states). The window's slots, resume and
  files came with the frontend later. Evidence: a state saved at a point down a frame, also inside an
  OAM DMA or a DMC fetch, and loaded into a console run elsewhere, runs identically to the console
  that saved it, for every board; a damaged file or another cartridge's is refused and leaves the
  console as it was; and 504 saves at random points of 28 games each loaded back and saved again to
  the same bytes.
- [x] **9.4 — Debugger hooks:** `Observer` (`include/observer.h`) on the console, and `Debugger` over
  it (ONBOARDING, Debugger hooks): a per-cycle bus trace callback, breakpoints and watchpoints. The
  `mos65xx-monitor` app is not reused: it is a Swift macOS app with its own 64 KB machine, so it
  cannot show a PPU, a mapper or the cartridge's address space; its design was followed (a breakpoint
  stops before the instruction, a watch is a range of read, write or both). Differences: a watchpoint
  stops at the end of the cycle, because the console is cycle-exact and a read-modify-write has two
  write cycles, and it counts every access reaching the bus, DMA's and dummy ones included; the
  frontend filters. A debugger that never hits changes no tick or dot, and the observer costs about
  2% of a frame in Release. Not done: a pane in the window (9.6, below), trace formatting (the library
  has `m6502_format_trace`), and PPU/APU register breakpoints other than by address.
- [x] **9.5 — CI** (GCC, Clang, Apple clang, MSVC), strict warnings and sanitizers.
  `.github/workflows/ci.yml` has three jobs (ONBOARDING, Files). `build` is Release with
  `QNES_STRICT_WARNINGS` and the unit tests on Linux GCC, Linux Clang, macOS Apple clang and Windows
  MSVC; `sanitize` is Debug with `M6502_SANITIZE=ON` (ASan and UBSan, the first finding stops the run)
  on the first three; `frontend` builds the window on a Mac with Homebrew's wxWidgets. The CPU
  library is checked out beside this one, assumed to be `<owner>/mos65xx`. The ROM suites are not in
  CI, as the ROMs are in neither repository. Run here: the workflow's commands on Apple clang, and
  strict Release and ASan+UBSan on GCC 14 (and 16, in Docker with hand-run compiles), all clean; GCC
  16 found two warnings, both fixed. **Not run:** Linux Clang, MSVC, GCC 13 (ubuntu-latest's), the
  frontend job with a clean Homebrew, and the workflow itself, so its first run may still find
  warnings, MSVC's `/W4` the likeliest.
- **9.6 — Debugger pane in the window** (added 2026-12-25, split in two as one review is too much):
  - [x] **9.6.1 — Text:** `frontend/debug_view.h`, no wxWidgets: `format_registers` and
    `disassemble` (forward from an address, through `m6502_disassemble` on a CPU of its own over
    `CpuBus::peek`, so a read has no side effect). **Gate:** `tests/test_debug_view.cpp`: the
    registers line after reset, the flags, a listing with lengths, no change to the console, the
    wrap at `$FFFF`.
  - [x] **9.6.2 — The window:** A Debug menu and a pane (registers, disassembly from PC, breakpoint
    list with add and remove by hex address) over a `Debugger`; Break, Continue, Step instruction
    and Step frame. A stop pauses the emulation without pushing audio; watchpoints and a trace
    are a later piece. **Gate:** builds, and the window is run and driven by hand or by
    the computer-use tools, which this plan has not done for the window before.
    Done (2026-12-25): `frontend/debug_pane.h` (`DebugPane`, a separate window, Machine >
    Debugger, Ctrl/Cmd+D) and the `Frame`'s wiring in `main.cpp`. Driven in the real window on Mega
    Man 3 with the computer-use tools: Stop paused it, Step ran one `INX` (2 cycles), Step frame
    29,780 cycles (one NTSC frame), a breakpoint typed as `$FEC3` stopped Continue there with the
    status naming it, Remove let Continue run on, closing the window left the game running and
    reopening it worked. Not driven: a watchpoint (there is no way to add one in the window), a
    PAL game, a jammed CPU, and the keyboard shortcut. A game paused at a frame's end or on a
    watchpoint is usually mid-instruction, so the listing from PC is wrong until a Step; the status
    says so (`between_instructions`, which asks the library to set the registers to themselves).
    The registers are shown as of a stop, not live while running.
    Redesigned (2026-12-25, after the first versions put every control in one column): one
    Pause/Continue button with Step and Step frame and F8/F10/F11, a CPU box, and Code,
    Breakpoints and Trace tabs, with a double-click in the listing to toggle a breakpoint and one form
    and list for breakpoints and watchpoints. Driven in the real window: the double-click, a hit
    breakpoint, Remove selected, a Write watch on `$2000-$2007` stopping the game, the trace tab.
    Not driven: F8/F10/F11 (the automation does not send F-keys), Delete in the list, Remove all,
    Return in the field, a smaller window.
- **9.7 — Watchpoints, a trace and vsync in the window** (added 2026-12-25; one review each):
  - [x] **9.7.1 — Watchpoints:** An address or range (`$2000-$2007`) and read, write or access, added
    and removed in the pane over `Debugger::add_watchpoint`, kept by the `Frame` like the
    breakpoints. The `Debugger` stops on every access that reaches the bus (opcode fetches, dummy
    reads and DMA included, its documented behavior), and the window does not filter. **Gate:** tests
    of the address parser and the watchpoint text; the window driven (a write watch on `$2000` or
    `$4014` stops the game and the status names it).
    Done (2026-12-25): `parse_address`, `parse_range` and `format_watchpoint` in `debug_view.h`
    (tests), a range field, a Write/Read/Either choice and Watch/Unwatch in the pane, the
    watchpoints kept in the `Frame` beside the breakpoints. Driven on Mega Man 3: a write watch on
    `$2000` stopped Continue with "wrote $08 to $2000 (Step finishes the instruction)", Unwatch let
    it run on to the title screen. Not driven: a read watch, a range, a watch on a PAL game. The
    stop is at the end of the cycle of the access, so the instruction is unfinished unless the access
    was its last cycle (a store's is).
  - [x] **9.7.2 — Trace:** A cycle or instruction trace (the library has `m6502_format_trace`) shown
    in the pane or written to a file; which is for that turn to settle, with a bounded buffer.
    Done (2026-12-25), shown in the pane (a Save... button later writes the kept lines to a file): `TraceLog` in `debug_view.h` keeps
    the last 2000 instructions (the nestest log's form: PC, bytes, text, registers, PPU position,
    cycle) from `Debugger::set_trace`, and the pane's Trace tab shows them, newest last, with a
    "Record trace" box. The library's `m6502_get_trace` was not usable (it needs the raw CPU, which
    the C++ wrapper keeps private), so a line is built from `Cpu::registers()` and `peek` at each
    instruction boundary. First version formatted every line when it was recorded and the window ran at
    about 45 frames a second with audio gaps; it now keeps a small record and formats on request:
    Mega Man 3 at 60.3 fps without and 59.7 with the trace, "Audio ok" (a Debug build). **Gate:** met by
    tests of the line text, the bound, one line per instruction and `clear`, and the window driven.
    Not done: writing a trace to a file; a cycle-level trace; lines are wider than the pane, so it
    scrolls sideways.
  - [x] **9.7.4 — Graphics viewer** (added 2026-12-28, after "How can the debugger be improved for game
    developers"; each numbered part is one review turn): a Graphics tab over the PPU's memory with no
    side effect.
    - [x] **9.7.4.1 — Pattern tables and palette:** `Ppu::peek_pattern` and `Ppu::peek_palette` (not
      through the PPU's bus, which tells the board the address), `palette_colors` and
      `pattern_table_image` in `debug_view.h`, and the tab: both pattern tables at 2x, a choice of the
      8 palettes to draw them in, and the 32 palette entries as swatches with their color numbers,
      refreshed every 200 ms while the game runs. **Gate, met:** unit tests of the tile layout (planes,
      the left pixel in bit 7, 16 tiles a row, table 1 at `$1000`), the palette's backdrop, and that
      a peek touches no board state; the window driven on Mega Man 3 (the title screen's tiles and
      colors, and a change as the game runs). The debugger window is taller (700) so the palette shows.
      Not done: the palette in use is not outlined; no tile can be clicked to show its address.
    - [x] **9.7.4.2 — Nametables:** a "Show" choice on the Graphics tab (Pattern tables or
      Nametables): the four tables as a 512 by 480 picture from the nametable, attribute and pattern
      bytes (`nametables_image`; the background's pattern table from `$2000` bit 4), dotted lines between
      the tables, the scroll window as a red rectangle that wraps (`scroll_position`, from the
      temporary address t and the fine X, so it is what the game last wrote with `$2000` and `$2005`,
      not the mid-frame address), a line with the mirroring (`Console::mirroring`), the scroll and the
      pattern table, and a line under the picture naming the tile under the pointer (its address, byte,
      attribute address and palette). The tab now scrolls. **Gate, met:** tests of the table order, the
      attribute quadrants, the pattern table choice, the scroll from t, and the tile text; the window
      driven on Mega Man 3 (vertical mirroring shows `$2000` equal to `$2800`; the red window at 0, 0;
      scrolling the tab to the palette; five seconds of play with the view open). Not done: the hover
      line was not driven (the tools cannot move the pointer without a click); only tested by its text;
      no click to edit a tile; no per-line scroll for split screens.
    - [x] **9.7.4.3 — Sprites:** a "Sprites" choice on the Graphics tab: the 64 sprites of OAM as a
      sheet of 8 by 8 cells (`sprite_sheet_image`; 8 by 8 or 8 by 16 by `$2000` bit 5, each in its own
      sprite palette with its flips, transparent pixels dark grey, hidden sprites (Y of `$EF` or more)
      dimmed), a line naming the sprite under the pointer (`sprite_text`: OAM address, x, y, tile,
      palette, behind, flips) with a rectangle on its cell. **Gate, met:** tests of the palette, the
      flips, 8 by 16 tile and table choice, the 8 by 8 table from `$2000` bit 3, hidden Y and the
      text; the window driven on Mega Man 3's title screen (the cursor is sprite 0, the other 63
      dimmed). Not done: the hover line was not driven in the app; the 8 sprites of the line just
      evaluated (secondary OAM) are not shown; the sheet is a list by OAM index, not positioned on
      the screen.
  - [x] **9.7.5 — Symbols and labels** (added 2026-12-28, from the same debugger list): names for
    addresses, from a Mesen label file (`.mlb`). **Evidence:** the format is documented by Mesen's
    author (https://mesen.ca/docs/debugging/debuggerintegration.html and the nesdev thread
    https://nesdev.nes.science/f3/t16619.xhtml): `Type:Address[-Address]:Name[:Comment]`, hex, types R
    (internal RAM), G (a CPU address), P, S and W (offsets into PRG ROM, save RAM, work RAM). No
    verifiable spec was found for FCEUX `.nl` (its help page returned 403 and the searches only
    quoted examples), ld65's `-Ln` file (the docs name the option but give no line syntax) or WLA-DX
    `.sym` (404), so those are not read. **Behavior chosen:** R and G labels are kept; P labels are an
    offset into the ROM file's PRG data whose CPU address depends on the mapper's bank at the time, and
    no document says S and W offsets start at `$6000` on every board, so P, S and W lines are counted and
    left out, not guessed (a game's own `.mlb` therefore gives only its RAM and register names until a
    bank-aware mapping is designed). The Code tab gains a Label column and names the addresses in
    operands (`LDA PPUSTATUS,X`, `BNE Loop`, `name+4` inside a range; `#$10` is a value and stays); the
    Breakpoints list shows `$FE00 (ResetCode)`; the breakpoint, watchpoint and Go to fields take a label
    for an address (a label wins over hex of the same spelling; `$ABC` is always hex). `<ROM name>.mlb`
    beside the ROM loads with the game, as Mesen does; a "Labels..." button loads another. **Gate,
    met:** tests of the parse (types, ranges, `$`, CRLF, comments, rejected lines and the count of
    them), the lookup and `name+N`, same-name replacement, address fields, operand naming including the
    library's own branch text; the debug build on Mega Man 3 with a `.mlb` made for it (auto-load,
    named operands, the Label column, a breakpoint typed as `ResetCode` listed as `$FE00 (ResetCode)`;
    the file was removed after). Not done: the "Labels..." file dialog was not driven; the Memory tab
    does not show names; P labels (see above); no export or editing of labels; labels persist only
    in the file, not per game in the app.
  - [ ] **9.7.3 — Vsync:** Whether the picture can be drawn on the display's refresh with
    wxWidgets or a platform call, found out and recorded before any code (the plan's note that
    wxWidgets has no portable wait is from 2026-12-25 and was not looked up). **Gate:** the evidence
    first; then, if there is a way, a draw that follows it with the audio pacing kept.
    **Evidence (2026-12-25, this MacBook, built-in display reported as 120 Hz by
    `wxDisplay::GetCurrentMode().refresh`, wxWidgets 3.4.0, Mega Man 3):**
    - *What the window does now* (a temporary probe in `show_frame`, removed): in a Release build 1,643
      frames were emulated in 27.3 s (60.09 a second, the audio's pace) but 1,513 were drawn
      (55.3 a second): in 131 ticks (8.7%) the timer ran late, two frames ran and only the last was
      drawn. The draw intervals scattered between 8 and 28 ms (mean 18.1, sd 6.4) for a 16.6 ms
      frame, with the 8 ms `wxTimer`. Mapped on a 120 Hz refresh, 140 of 3,279 refreshes advanced two
      emulated frames at once (a visible skip) and the rest one or none. A Debug build is far worse
      (42 draws a second). Launching the binary from a shell instead of as an application throttled
      the timer further (also 42 a second): the timer's regularity is the OS's to give.
    - *What wxWidgets offers:* `wxGLCanvas::SetSwapInterval(n)` (since 3.3.2; the 3.3 docs: "minimum
      number of video frame periods per buffer swap", 1 to enable, 0 to disable, -1 adaptive; it
      returns `NotSet` "if the function is not implemented for the current platform"). The
      installed 3.4.0 has it in `wx/osx/glcanvas.h` and the `wx_osx_cocoau_gl` library is present. A
      scratch program (a `wxGLCanvas` clearing and swapping from the idle handler) printed
      `SetSwapInterval(1) -> Set`, mean swap interval 8.37 ms (median 8.34; p5 2.5, p95 14.2) at
      interval 1, and 0.34 ms at interval 0: so on this Mac a swap with interval 1 follows the
      120 Hz display. There is nothing in wxWidgets for a refresh callback without GL.
    - *What it would cost:* `Screen` is a `wxPanel` painted with `wxPaintDC` (scaling a `wxImage` on
      the CPU, text and translucent labels with `wxDC`). On a GL canvas the picture becomes a texture
      and the hint, toast and paused badge need another route (text drawn into a bitmap and
      uploaded, or kept outside the canvas); the target links `wx_osx_cocoau_gl` and, on a Mac,
      Apple's OpenGL framework, which Apple has deprecated (it still works on macOS 27.3 here). The
      refresh-driven loop would replace the 8 ms timer as the thing that runs frames, with the audio
      ring still deciding whether one is due. Not measured: how the GL route behaves when the window
      is covered or on a display of another rate (a 60 Hz one, or 120 Hz showing 60.1 frames a second,
      which beats against the display whatever drives it), and Linux and Windows at all.
    - *Not vsync, and cheaper:* the skipped draws come from running every due frame in one tick and
      drawing the last. Running at most one frame a tick when the audio ring has room (it holds
      three frames) would draw every emulated frame, with the same timer.

    **Done (2026-12-25), chosen by the user: draw every frame.** With sound, `run` runs at most one
    frame a tick (`frames_per_tick`); without it the old catch-up and drop stays. Same probe, Release
    build, same ROM: 1,680 draws for 1,679 frames emulated in 27.9 s (60.2 a second, against 55.3
    before); on a 120 Hz refresh 31 of 3,349 refreshes advanced two frames (0.9%, against 4.3%);
    the draw interval's spread is unchanged (sd 5.8 ms, against 6.4), so the timer's jitter remains
    and, on a 60 Hz refresh, 13% of refreshes still skip or repeat (against 18%). The window runs at
    59.7 fps with "Audio ok". **Not done: vsync itself**, so this step stays open: the GL canvas
    with `SetSwapInterval(1)` is the way, and its cost is above; it would be its own step.

### 10. PAL

Goal: a console that runs a PAL cartridge (2C07 PPU, 2A07 CPU) at its own frame rate, chosen by the
caller; NTSC stays the default and its 394 tests and every ROM suite stay as they are. Each number
below is to be found on the nesdev wiki (PPU frame timing, CPU, APU Noise, APU DMC, APU Frame
Counter, PPU palettes, NES 2.0 header) or in a test ROM's documentation and recorded in the code
comment before it is used; none is taken from memory. Dendy (a PAL-region famiclone, 3 dots per CPU
cycle) is not in this step. A save state records the region, so a state of one is refused by the
other.

- [x] **10.1 — `Region` and plumbing:** `enum class Region { ntsc, pal }` (`include/region.h`) passed to
  `Console` and on to `Ppu` and, through `CpuBus`, `Apu`, each with a `region()` accessor and NTSC as
  the default. No PAL behavior yet: the NTSC constants stay constants, and each becomes a per-region
  value in the step that finds its PAL figure (10.2-10.4), as inventing one here would be a guess. The
  state file did not record the region until 10.6.1. **Gate:** The full suite unchanged; a test
  that `Console` defaults to NTSC.
- [x] **10.2 — PPU frame timing:** Lines per frame, the vblank and pre-render lines and no odd-frame
  skipped dot for PAL. Evidence (2026-12-25, nesdev wiki, read through Chrome as the site blocks
  scripted fetches): "Cycle reference chart" gives 70 vblank lines, 1 post-render and 1 pre-render
  line, and 341 × 312 = 106,392 dots a frame for the 2C07, the odd-frame term being NTSC's alone;
  "PPU rendering" says PAL PPUs render 70 vblank lines instead of 20. So vblank is set at (241,1) as
  on NTSC and the pre-render line is 311. Confirmed in 10.5 (wiki "PAL video", scanline
  timing): "VBlank is cleared on scanline 311" in the 2C07, with the flag set on 241. ("PPU frame
  timing" itself lists PAL as a to-do.) The chart's "239-line picture" is a
  display height, not a line the PPU skips: the wiki says PAL renders as NTSC does. **Gate:** Cycle tests: vblank set at its dot, a frame is 341 dots by the
  region's line count (106,392 for PAL, the same each frame), and the skip's absence with rendering
  on.
- [x] **10.3 — CPU to PPU ratio:** `Console::run_dots` runs 3 or 4 dots per CPU cycle by a
  remainder, 16 dots to 5 cycles. The wiki's CPU/PPU alignment for PAL is recorded, and the sample
  position of the interrupt poll (Open decisions) is kept as for NTSC unless the wiki says otherwise.
  **Gate:** Tests that 5 cycles run 16 dots and which cycles run 4; OAM DMA, DMC DMA and NMI timing
  tests repeated for PAL with their expected cycle counts. Done (2026-12-25): the wiki ("Cycle
  reference chart", "PPU") gives 3.2 dots a cycle, 5 master clocks to a dot and 16 to a CPU cycle;
  it does not say which of five cycles has the fourth dot, so it is the fifth from power-on (the
  alignment is a choice, like the NTSC one), kept as a count of fifths of a dot in `Console`, which
  a state now holds (format version 2). The poll position is as NTSC. Tests: the 3,3,3,3,4 pattern,
  an OAM DMA holding 16:5 and the first NMI's cycle (25,692); the DMC DMA goes through the same
  `run_dots` and has no PAL test of its own.
- [x] **10.4 — APU:** The PAL noise period and DMC rate tables, the frame counter's step cycles and
  the CPU clock the resampler uses. **Gate:** One test per table, an entry or step against the wiki,
  and the sample count per frame at the region's frame rate. Done (2026-12-25, nesdev wiki "APU Noise",
  "APU DMC", "APU Frame Counter", "Cycle reference chart"): noise periods `4 8 14 30 60 88 118 148
  188 236 354 472 708 944 1890 3778`; DMC `398 354 316 298 276 236 210 198 176 148 132 118 98 78 66
  50`; frame counter steps 4156, 8313, 12469, 16626 (flag, then quarter and half) and 16627 APU
  cycles, 20782 and 20783 for the 5-step sequence, which as for NTSC are doubled, plus one for the
  quarter and half clocks (8313, 16627, 24939, 33253; wrap 33254, as the wiki's "every 33254
  CPU cycles"; 41565 and 41566); CPU clock 26.6017125 MHz / 16. The write delay of `$4017` (3 or 4
  cycles) is taken as for NTSC: the wiki gives one figure. Not done: the 2A07's DMC DMA halting on
  an instruction's first cycle (APU DMC page), which the wiki says avoids the controller-read
  conflict; Dendy would use the NTSC tables. The DMC's pitch notes the table's `$4` and `$C`
  entries as off their intended pitch; they are used as the wiki lists them.
- [x] **10.5 — Palette:** The wiki's PAL color and emphasis bit differences (PLAN, 4.4 notes the
  NTSC build does no PAL swap of the emphasis bits). If the wiki gives no generator for the 2C07, the
  NTSC table is reused and the gap recorded here. **Gate:** Tests on the emphasis bit order and on
  any entry the wiki gives.
  Done (2026-12-25; wiki "PPU registers" PPUMASK, "Cycle reference chart", "PPU palettes", "PAL
  video"): the emphasis bits are exchanged on PAL, as the mask's bit 5 is green and bit 6 is red
  (the pixel keeps blue, green, red as bits 8-6 of its entry, so `rgb` is unchanged and the
  exchange is in `Ppu::store_pixel`). The colors are not: `rgb` stays the NTSC table for every
  region. The wiki gives the 2C07 only as a downloadable `2C07_wiki.pal` (made with `pally`,
  `-ppu 2C07 -phd 4 --delay-line-filter`; not on this machine, and downloading needs the user's
  permission) and as prose: the burst is at phase `$x7` instead of `$x8`, a hue shift of 15 degrees
  against the 2C02's "-15" on one page and "15" on another, with no sign given for this decoder's
  angle; and PAL's line-by-line V inversion with a delay line, which loses saturation. Applying a
  guessed rotation would be inventing it, so the gap stays: PAL colors are the NTSC profile's. To
  close it: the file or the `pally` source, then a decoder step and a test against its entries.
  PAL's black border was done later (2026-12-25, wiki "PAL video" Larger border, "PPU rendering"):
  the top line and the left and right 2 pixels are black (`$0F`) whatever the backdrop, with rendering
  on or off, untouched by greyscale and emphasis, in `Ppu::store_pixel`; sprite 0's hit is unchanged.
  The TV's blank bars of the 288-line picture are not the PPU's and are not modeled. Not done: the
  2C07's forced OAM refresh was
  done later (2026-12-26): see Open decisions, "The 2C07's OAM refresh".
- **10.6 — Loader and frontends:** Split in two, as the pieces are different reviews.
  - [x] **10.6.1 — Loader and state:** `parse_ines` reads the NES 2.0 timing field (byte 12, bits
    0-1: 0 RP2C02, 1 RP2C07, 2 multiple-region, 3 UA6538 "Dendy"; the wiki's NES 2.0 page) into
    `Cartridge::timing`; iNES 1 has no field and is NTSC. `region_of(Timing)` is the console's
    region for it: NTSC and PAL as themselves, "multiple" as NTSC (the page says such a game runs as
    intended on either, and the caller may choose PAL), and none for Dendy, which the console does
    not have (3 dots a cycle, a 15 divider and 51 post-render lines, per the Cycle reference
    chart): a frontend must say so or take an explicit region, not run it silently as NTSC. A state
    file now records the region first, and a console of the other region refuses it and is left as
    it was (format version 3). **Gate:** Header tests per timing value, the mapping, and the state
    refused across regions.
  - [x] **10.6.2 — Frontends:** `qnes_dump` and `qnes` take a region option (`--region`, default from
    the cartridge's timing); the window paces by the region's frame rate (50.0070 Hz for PAL, by
    the Cycle reference chart) and the audio and state slots follow, and it shows the region; a
    Dendy ROM without an explicit region is refused with a message. **Gate:** The dump of a PAL
    console is a 312-line frame's picture; the window shows the region and its rate.
    Done (2026-12-25): `qnes_dump --region ntsc|pal` (default from the header, Dendy refused without
    one, the region printed) and Machine > Region in the window (Automatic, NTSC, PAL; kept in the
    settings; a change builds the open game again). The window's frame rate is 60.0988 or 50.0070
    Hz by region (the chart's 1,662,607 / 33,247.5), the sound and the state slots follow the
    console, and the status strip's detail text ends with the region. The window has no command-line
    region option (the menu is its option). Checked: `qnes_dump` by hand on made-up 16 KB ROMs (PAL,
    NTSC, iNES, multiple and Dendy headers; a PAL ROM with mask `$40` gives the NTSC `$20` ROM's
    picture); the window was built and started with a PAL ROM and ran 6 seconds without output, but
    its picture, the pacing, the menu and the region switch were not looked at or timed.
- [x] **10.7 — PAL test ROMs:** The PAL builds of blargg's APU and timing tests, if any exist, run
  under `qnes_blargg` through a `QNES_*_DIR` cache path, skipped when empty. Downloading a ROM needs
  the user's permission (name, source, size). **Gate:** Those that apply pass; a failure is recorded
  under Open decisions, not tuned around.
  Run (2026-12-25, with the user's permission; blargg's `pal_apu_tests` from
  github.com/christopherpow/nes-test-roms, the ten `.nes` files of 16,400 bytes and `readme.txt` of
  5,557, now in `../nes-test-roms/pal_apu_tests/`, outside the repository): as a PAL console
  (`qnes_dump --region pal`, 600 frames, the screen read as a picture) 01.len_ctr, 02.len_table,
  03.irq_flag, 04.clock_jitter (also its jitter checks), 05.len_timing_mode0, 06.len_timing_mode1,
  07.irq_flag_timing and 08.irq_timing PASS. **10.len_halt_timing fails #3** ("length should be
  clocked when halted at 16629") and **11.len_reload_timing fails #4** ("reload during length clock
  when ctr = 0 should work normally"). Not tuned around. **Cause found, fixed in 10.8:** a `$4000`-`$400F` write
  (halt, bit 5 of register 0, or the length load, register 3) that lands in the same cycle as a
  half-frame clock must take effect *after* the clock, and a load there is ignored if the clock
  changed the counter (the ROMs' readme and `11.len_reload_timing`). Here the bus write runs before
  the APU's tick, so it lands before the clock: the halt stops the clock (10 #3), and a load of 2 is
  then clocked to 1 (11 #4). A trace of both ROMs shows the writes at frame cycle 16626, one before
  the step at 16627. A scratch copy (not in the repository) that defers such a write to after the
  tick's clock, and ignores a load when that clock decremented the counter, passes both ROMs, keeps
  01, 04, 05 and 06 byte-identical and the 406 unit tests green. The same order is in the NTSC
  path, so it is not PAL-specific; the NTSC builds (`apu_test`, not local) would confirm. 10.8 is that fix.
  **With it all ten pass** by the screen. The runner could not read them: they report on the screen and by
  beeps, not at `$6000`. **Done:** until a ROM signs on at `$6001`, `qnes_blargg` reads the
  nametable the PPU shows (new `Ppu::peek_nametable`, no side effect; the tiles are ASCII) about
  every frame and takes a line starting "PASSED" as result 0 and "FAILED" as 1 (the ROM's own number
  is on the printed line). A ROM that signs on keeps the `$6000` protocol, so no NTSC result
  changed. **Gate, met:** `QNES_BLARGG_PAL_DIR` registers `blargg_pal_<name>` for the ten ROMs and
  all ten pass under CTest (0.06-0.1 s each); the same ROMs run as NTSC fail with their own
  messages and exit 1 (05 and 10 "#2", 08 "#3"), so a failure is seen; all 21 NTSC ROMs of the
  other suites report as before, and `cpu_dummy_reads`, which also reports on screen, now passes
  in the runner; 411 tests, 0 failed.
- [x] **10.8 — Length writes in a half-frame clock's cycle:** A write to a channel's first register
  (the halt flag) or its fourth (the length load) in `$4000`-`$400F`, in the cycle in which the frame
  counter clocks the length counters, takes effect after the clock, and a load there is ignored if
  the clock changed the counter. Region-independent (see 10.7's note: the cause and the trace).
  Done in `Apu::write`: when `half_frame_next()` says the tick will clock the half-frame units, the
  lengths (only the lengths; the sweep and the envelope are left to the tick, as nothing documents
  their order against these writes) are clocked first as an early clock, which blocks a load for the
  cycle if it changed the counter, and the tick skips them. `Console::run_dots`' order (CPU access,
  dots, APU) is unchanged. The pulse, triangle and noise channels and both frame-counter modes; the
  reset-time clock in mode 1 (`$4017` bit 7) is a cycle of its own and is left as it is. The state
  holds nothing new: the flag lives within one cycle, so there is no state version 4 (the draft
  expected one). `step_frame_counter` now asks `half_frame_at()` for the half clocks, so the check
  and the clock are one condition. **Gate, met:** cycle tests in `test_apu.cpp` for NTSC and PAL
  (halt set and cleared, load onto a counter of 6 and of 0, each of the four channels, one cycle
  before, in and after the clock; the block ends with the cycle; the 5-step clock); `10.len_halt_timing`
  and `11.len_reload_timing` pass as PAL by `qnes_dump`, and 01-08 render as before byte for byte;
  410 tests, 0 failed; the NTSC `qnes_blargg` ROMs (`cpu_interrupts_v2`, `instr_timing`, `oam_*`,
  `ppu_open_bus`, `ppu_vbl_nmi`) all report `$00`, and `cpu_dummy_reads` ends as it did before this
  step (no `$6000` result; it reports on screen, see 9.1; 10.7 reads it). nestest and an NTSC `apu_test` are not
  local, so they were not run.

Each sub-step also updates `ONBOARDING.md`.

## Open decisions

- Whether the PPU/APU step before or after the CPU's access within a cycle (affects a few register-
  race tests). Settled as far as the tests go (blargg `ppu_vbl_nmi`, in `Console::run_dots`): the
  CPU's access comes first, then the cycle's three dots, then the CPU's interrupt poll, which sees
  the pin as those dots left it. Which of the three PPU/CPU alignments a real console has is not
  settled and the ROMs do not tell: they synchronize to the flag, so moving the access by 1-3 dots
  changes none of their results. The poll after the dots is what tests 05 and 07 need; with the
  poll before them both fail by 3 dots. The NESdev wiki does not say where the CPU samples.
- Which frame is odd at power-on, and the PPU's initial dot and line (step 3.1). The wiki states
  neither; the PPU starts at line 0, dot 0 (where the nestest log starts) in an even frame, so the
  first pre-render line to be shortened is the one that ends the first frame. Test 09 passes with
  it. `10-even_odd_timing` (the ROM's source is in `../nes-test-roms/ppu_vbl_nmi/source/`) passes
  only if the skip sees a `$2001` write 3 dots after it, turning rendering on and off alike
  (`Ppu::skip_mask_lag`, `skip_mask`); it fails its test 3 without the lag (`08 07`, wants `08 08`).
  Found by sweeping the lag for enabling (0-6), the lag for disabling (0-6) and the dot the skip
  looks at (337-339) on a scratch copy: that is the one combination that passes, printing the
  `08 08 09 07` of the ROM's header; the 3 is inside the wiki's "3-4 dots later" for a `$2001`
  write. The lag is applied to the skip only: the rest of rendering still follows a write at once
  (see the unmodeled list below), as the ROM does not show that it lags. Not shown by it: whether
  sprites alone (bit 4) enable the skip as the background does (both do here), and which frame is
  odd at power-on, which stays provisional. Across 600 frames of the 35 ROMs that load, frames and
  audio are identical with and without the lag. After a reset button press the netlist restarts its
  beam at (0,0) (see the write-ignore decision below); `Ppu::reset` now does the same.
  Cross-check against the transistor-level netlist of metalnes (2026-12-27; MIT, but its
  Visual2C02/2A03 data has terms not seen, so nothing was copied; run headless in a scratch folder
  outside the repository, with small test ROMs sweeping a `$2001` write across (261,339)): the
  skip is decided by whether the rendering signal is high at (261,339). That signal follows a
  `$2001` write 3 dots after the write cycle starts (the mask bits themselves 1.5 dots after it,
  at the cycle's second half). An enabling write whose data is latched at dot 337 or earlier gets
  the skip and one latched at 338 or later does not; a disabling write latched at 336 or earlier
  loses it and one at 337 or later keeps it. With the latch 1.5 dots into the cycle that is a
  write starting 3 or more dots before dot 339: the lag of 3 agrees. The odd frames of the
  netlist are those ending at vblank 1, 3, 5, ... as here (seen at 3, 5 and 7; the first could not
  be tried, as the write-ignore window below blocks `$2001` in it), so the choice above agrees too.
  Limits: one CPU/PPU alignment (the netlist's), and qnes's own boundary was only read to about a
  dot, as the beam position after a skipped dot is off by one in the probe. Whether the rest of
  rendering follows the write at once, as here, or at the 3 dots, was not traced.
- The PPU ignores writes to `$2000`, `$2001`, `$2005` and `$2006` for about 29,658 CPU cycles after
  power-on or reset. Modeled (2026-12-27, `Ppu::write_ignore_`): writes to the four registers load
  the I/O latch and do nothing else, the toggle included, until 261 * 341 - 1 = 88,999 dots have run
  since power-on or `Ppu::reset`, so a write whose cycle starts at (260,340), 89,000 dots in, is the
  first to count (the derived rule below, from the netlist). The wiki gives the cycle count, not a
  dot, and says the window ends at the pre-render line; the dot comes from the netlist, and no
  test ROM covers it (the blargg ROMs wait two vblanks, so they pass either way). The count starts
  at the power-on or reset call, not at a beam position (`Ppu::reset` also puts the beam at (0,0)). PAL uses the
  same formula with its own pre-render line (311), the wiki's cycle count unchecked there. The state
  file carries the counter (format version 5). Open: the 16 cycles
  against the wiki, and the power-on values the wiki calls random (the vblank flag starts clear
  here). Tests that write to a fresh PPU call `end_write_ignore()` first.
  Cross-check against the transistor-level netlist of metalnes (2026-12-27; same provenance and
  limits as the note under the odd-frame decision above): only `$2001` was tried. Counting from the
  PPU's (0,0) after the reset (its harness holds `res` high for 192 half-clock steps, then low),
  `$2001` writes in the first frame's vblank had no effect on the mask bits: at (241,~25) `$1E`, at
  (249,~339) `$08`, at (258,~312) `$10`; a write of `$18` at (5,~285) of the next frame did. A sweep
  of one write at 1-cycle steps over 121 runs found the end: a write latched at (260,338) is
  ignored, one latched at (261,0) takes effect 3 half-clock steps later, at (261,1), and one latched
  at (261,3) takes effect at its own latch, as usual. So the window ends at dot 1 of the pre-render
  line (where the vblank flag clears; a write already in progress is not lost, its strobe is still
  on when the window releases), 261 * 341 + 1 = 89,002 dots or 29,674 CPU cycles after the PPU's
  (0,0). The wiki's "about 29,658" is 16 cycles less; unexplained (where the CPU's reset sequence
  starts relative to the PPU's (0,0), or the figure is approximate). The same sweep with `$2000`
  (`$03`), `$2005` (`$F8`) and `$2006` (`$3F`) gave the same result, run for run: ignored when
  latched at (260,338), the bits of `t` set at (261,1) for a write latched at (261,0), and at the
  write's own latch from (261,3) on. So the four registers share one release, at (261,1). An ignored
  write does not flip the write toggle (`w`): with two `$2005` writes, two `$2006` writes, a
  `$2002` read and one more `$2006` write in the window, the netlist's toggle (`hvtog`, 0 from
  power-on there) never moved and every write was taken as a first write (`$2005` horizontal,
  `$2006` high byte); after the window the same ROM flips it at the end of each write. So the
  second of two `$2006` writes right after power-on is lost with the first. A write whose strobe
  (12 half-clock steps from the data latch, half a CPU cycle) is still on at the release counts in
  full: the one latched at (261,0) is taken at (261,1) as a first write and flips the toggle at the
  strobe's end, and a following write 4 cycles later is the second (`$2006` high then low, `$2005`
  horizontal then vertical); one whose strobe ended before the release (latched at (260,338)) is
  ignored and does not flip it, so a write after it is the first. In whole CPU cycles that is one
  case, the write whose cycle starts at (260,340) and latches at (261,0). `$2007` is not in the
  window: three writes in it, three after it and one swept across the release all pulse the write
  trigger, take the PPU's /WR low 31 half-clock steps after the latch and step `v` at its end 8
  steps later, the same before and after (261,1). Not traced: the toggle's power-on value in
  hardware (0 in the netlist, which is not evidence; `v` also starts at 0 there). The reset button
  (the netlist's `res` pulled high for 192 half-clock steps and let go, pressed mid-frame and in
  vblank): the window starts over at the release and ends at (261,1) of the first frame after it,
  89,002 dots later, the same as at power-on; writes to `$2005` and `$2006` in it were ignored and
  left the toggle alone. The press also cleared the mask bits (`$2001`), the NMI enable (`$2000`
  bit 7) and the write toggle, as `Ppu::reset` does, and put the beam at (0,0) at the
  release (the next vblank came 654,720 steps, 240 lines, later); `Ppu::reset` now does that too
  (2026-12-27; the netlist is the only evidence, the wiki's page was not readable from here).
  A vblank flag that was set stayed set through the press and fell at (0,73), unexplained;
  `Ppu::reset` clears it at once (73 dots early: a choice, not evidence). Not checked: that the beam reset is real-hardware behavior and not only the
  Visual2C02 model's (the wiki's reset table is the check), the odd-frame state and `v`, `t` and
  the palette across a press.
- The NMI pin's delay after the flag (step 3.3): the wiki says a status read on the dot before the
  flag rises, or on the same dot or the one after, keeps the NMI from firing, and one two or more
  dots after does not, without dot numbers or the CPU's alignment. It is modeled as a pin that rises
  2 dots after the flag (`Ppu::nmi_rise_delay`), so reads at (241,0), (241,1) and (241,2) cancel it.
  `ppu_vbl_nmi` 02, 03, 04, 06, 07 and 08 agree with it (06 is the one that pins the 2 dots).
  Cross-check against the transistor-level netlist of metalnes (2026-12-27; same provenance and
  limits as the note under the odd-frame decision above): the PPU's /INT pin falls in the same dot
  as the flag rises, so the 2 dots are not a pin delay but the window in which a `$2002` read
  takes the pin back up before the CPU has latched the edge. Test ROMs that poll `$2002` in a loop
  and enable NMI, with the loop's phase swept over 20 cases, gave (offsets in dots from the flag's
  dot (241,1), taken where the read's data is latched; the data flips from `00` to `80` between
  -1 and 0 in the netlist and in qnes alike): a read at -4 to -2 does not stop the NMI; at -1
  (reads `00`) and at 0 (reads `80`) it does; at +1 (reads `80`) it does not (one sample) and
  from +2 to +4 it does not. qnes, given the same ROMs, cancels at -1, 0 and +1 and not at -2 or
  +2 and later. So the one dot where they differ is +1: the netlist's window is 2 dots wide, qnes's
  3. The wiki's "or one later" supports qnes. Not settled: the netlist has a single CPU/PPU
  alignment and its pin is low for only 1-2 dots at +1, so the edge the CPU latches there depends
  on where its sample falls; the alignment is itself open (first decision above). Not changed
  (`ppu_vbl_nmi` 06 pins the 2 dots, and it passes); a ROM that sweeps the alignment would tell.
- Left unmodeled in step 4.2, all stated on the wiki (PPU_scrolling, PPU_registers): v takes `t`
  1-1.5 dots after the second `$2006` write (here at once); a `$2001` write turns rendering on or off
  3-4 dots later (here at once); a `$2000` write on dots 257-258 with vertical or four-screen
  mirroring draws the next line from the left table; a second `$2006` write at some dots sets one
  axis to the AND of the old and new values; a `$2007` write while rendering can corrupt VRAM
  (the access goes to v's address here) and a `$2007` access on the dot of a normal step probably
  does not double-step (it does here); turning rendering off mid-frame can corrupt OAM and, with v in
  `$3C00`-`$3FFF`, the palette. The wiki gives no dot for the shift registers and latches decaying
  after about 2 frames.
- MMC3 (step 8.3): the wiki names two IRQ behaviors (MMC3B and C "new": a latch of 0 gives an IRQ
  every line; MMC3A and NEC "old": only on reaching 0 from above) and recommends neither; the new
  one is the default, and NES 2.0 submapper 4 gets the old one (2026-12-25, below). It says A12 must have been low for three M2 falls; here 9 PPU dots, measured from
  when the board first sees A12 low (it sees only the addresses the PPU fetches or `$2006` and
  `$2007` put on the bus, so up to a fetch late). `$C001` set the reload flag and zeroed the counter (the wiki says both
  "clears" and "ORs to above 127"); see 2026-12-25 below for what it does now. Not stated: the
  power-on values of any register, the PRG RAM on or off (here on, writable), what writes to a
  disabled RAM do (ignored), a bank number past the ROM (wraps). Mappers 118 and 119, the MMC6
  (RAM protection scheme, submapper 1) and the pirate variants are not boards here.
- MMC3 old IRQ and the boards' gaps (2026-12-25, from the wiki's MMC3, NES 2.0 submappers, MMC1,
  Bus conflict and INES Mapper 191 pages, read that day). Done: NES 2.0 submapper 4 (Sharp MMC3A, all
  NEC) raises the IRQ only when the counter changes to 0 from another value. The MMC3 page says both
  "transition 1 to 0, whether from decrementing or reloading" and, for latch 0, "only when the
  scanline counter changes (decrements) to zero"; the first is taken, as it gives the single IRQ the
  page describes for latch 0 (the one a `$C001` reload makes). For that `$C001` now sets a reload flag
  (kept in the state) and ORs the counter with `$80` (Sharp's mask; NEC's are `$F0` and `$FF`; only
  that it is not 0 can be seen); submapper 0 and iNES 1.0 images behave as before. Submappers 1 (MMC6),
  2 (hard-wired mirroring) and 3 (MC-ACC, IRQ on the A12 fall) run as submapper 0. Also done: bus
  conflicts on UxROM, CNROM and AxROM for NES 2.0 submapper 2, where the wiki defines it ("bus
  conflicts occur, producing the bitwise AND of the written value and the value in ROM"; the ROM's
  byte is the one at the written address); submapper 1 and 0 (and iNES 1.0) have none, as the wiki
  has no default it can be held to and Front Fareast's boards had none. Mapper 66 has no submapper
  definition and no conflicts. Not done, and why: (a) MMC1's PRG RAM disable (bit 4 of the PRG
  register) is MMC1B only, MMC1A boards are mapper 155 on the wiki but most dumps say 1, the page
  gives no power-on value and no rule for writes, so a plain mapper 1 image keeps the RAM on; (b)
  SNROM's E bit and SOROM/SXROM RAM banking were left for the NES 2.0 RAM sizes, which the loader
  now reads (2026-12-25, below), since the CHR bits they use mean something else on other boards and
  the wiki's advice for iNES 1.0 (assume 32 KB) would bank the RAM of games that only write CHR
  numbers; (c) MMC6 (mapper 4, NES 2.0 submapper 1) is not
  described on the MMC3 page, which sends to the MMC6 page, not read; the one MMC6 game here
  (StarTropics II) is an iNES 1.0 image and runs as MMC3; (d) mapper 191's 256 KB form: the outer
  register at `$90AA` (any `$9xAA`, data bits 1-0) picks the fixed 8 KB banks (`$18`-`$1F`) and CHR
  A17 (values 0-2: CHR-ROM A17 = 1, CHR RAM off; 3: MMC3's A17 picks ROM or the 2 KB RAM), but the
  page does not say whether the same write also reaches the MMC3's `$8000` register (it is in its
  range), nor the bank-number layout, so it is still refused.
- MMC1 RAM boards (2026-12-25, from the wiki's MMC1 page and the NES 2.0 header sizes): with the
  sizes of a NES 2.0 header (`prg_ram_size` + `prg_nvram_size`) and CHR RAM, exactly 8 KB and a PRG
  ROM of 256 KB or less is SNROM (CHR bank 0's bit 4 is the RAM disable: "1: open bus"; the page
  says the bit is "merely for write protection" for emulation, so writes are lost too); 16 KB is
  SOROM (bit 3 of CHR bank 0 picks the 8 KB bank, as "SOROM implements only the upper S bit") and 32 KB
  SXROM (bits 3-2); a 512 KB ROM (SUROM) uses the bit for its PRG half, not the RAM. The page says
  the bits of both CHR registers must agree in 4 KB CHR mode and that the line then follows the PPU's
  fetches; CHR bank 0's are used in every mode, as the PRG half's bit already was. Other sizes
  and an iNES header (no sizes) are the 8 KB board, and a header of 0 does not take the 8 KB away;
  the RAM is 8 KB where it was, so those states and saves are unchanged. All the RAM is saved when the
  battery flag is set, not only the NVRAM part (the page does not say which part is which in a mixed
  board). Not done: SZROM (16 KB of RAM, CHR ROM, bit 4 picks the RAM bank), MMC1A and the
  2ME board (submapper 6). Checked on the 165 ROMs of `roms/` (all iNES 1.0): the same frames.
- MMC1 (step 8.2): the wiki gives no power-on value for the control register (only that the chip
  "seems to reliably" power on with the last bank fixed, and that this is "fragile"): `$0C`. It does
  not say what the PRG RAM does when disabled by bit 4 of the PRG register (MMC1B) nor what a bank
  past the ROM does: the RAM is kept on, banks wrap. PRG RAM is 8 KB, not the 32 KB it suggests for
  iNES images; SNROM's RAM disable and SOROM/SXROM's RAM banking are modeled from the header's sizes
  only (2026-12-25, below). The
  consecutive-write rule counts only the writes the board sees ("believed" to drop any write after
  any write on the previous cycle). MMC1A (mapper 155) and NES-EVENT (105) are not boards here.
- Latch boards (steps 8.1 and 8.5): bus conflicts are not modeled on mappers 2, 3, 7 and 66 unless
  a NES 2.0 header says submapper 2 (2026-12-25, above). The
  wiki: mapper 7 has none, emulators commonly have none for mapper 2, the original CNROM has
  AND-type conflicts but no default is given for mapper 3 without a submapper, and mapper 66 has
  conflicts of a kind the page does not give. Games that work with conflicts write the
  value the ROM holds, so they work without. A bank number past the ROM wraps and the power-on bank
  is 0: not stated. AxROM bit 4 clear is CIRAM A, as the wiki does not say which is which. NES 2.0
  submappers are read into `Cartridge::submapper`; UxROM, CNROM, AxROM and `Mmc3` look at it (above).
- APU frame counter and pulse channels (step 7.1), from the wiki's APU, APU Frame Counter, APU Pulse,
  APU Envelope and APU Length Counter pages. Stated: the step numbers (in APU cycles; here doubled
  to CPU cycles, plus one for the quarter and half frame clocks, which the page says come a cycle
  late), the frame flag set on three cycles of the 4-step mode only with inhibit clear and never in
  5-step mode, the `$4015` read clearing it, a `$4017` write with bit 7 clocking both units, the
  `$4017` effect 3 or 4 CPU cycles after the write, the waveforms, the length table, the envelope and
  sweep algorithms, pulse 1's one's complement negate, the mutes. Chosen, not stated: which CPU
  cycle parity gets the 3-cycle delay (an even cycle count here, as the page says only "during an
  APU cycle"); the clocks of a `$4017` write with bit 7 come at the delayed reset, not at the write;
  the timer starts at 0 and the phase resets to 0 on a `$4003` write; the sweep divider, a divider
  reloading on a write to `$4001`; power-on state is all zero, with the frame counter in 4-step mode,
  uninhibited, counting from the console's first cycle ($4017 and $4015 are not written at power-on:
  the wiki does not give their power-on value); a read of `$4015` leaves bit 5 as the data bus has
  it and does not load the bus. Not modeled: a flag set on the very cycle of a `$4015` read being
  kept (the page says it reads 1 and is not cleared; here the read clears it and the next cycle's
  set puts it back, which is the same for the cycles after the first), the length counter and
  sweep reloading on the cycle of a half-frame clock, the pulse channels' output (that is, no mixer
  or sound yet: step 7.4), and the sweep's clamp of a negative target, which no register value can
  reach. Famiclone duty tables are not modeled.
- APU triangle and noise (step 7.2), from the wiki's APU Triangle, APU Noise and APU Length Counter
  pages. Stated: the 32-step table, the timer at the CPU rate with period t+1, the sequencer running
  only while both counters are nonzero, the linear counter's reload-flag rule, the noise period
  table (NTSC; $F is 2046 on early RP2A03 revisions, here 4068), the 15-bit register starting at 1
  and its taps, the output gating, the envelope always running. Chosen, not stated: the order of the
  two 16-entry halves (15 down to 0 first, as the page's table reads), the sequencer holding its
  step when stopped (so `output()` holds, no reset to 0), the timer starting at 0, the noise timer
  counting its period in CPU cycles exactly (the table is "CPU cycles between shifts"), the noise
  envelope being the pulse's (the Noise page says it is an envelope; the code is shared), a
  triangle period under 2 giving its waveform as is (the page names no threshold; the mixer step
  can filter it), and the length counter being clocked by the half-frame clock for all channels as
  in 7.1. Not stated: the triangle's and noise's power-on state beyond the shift register's 1 (all
  else is zero here), and what the shift register does on reset ("not affected": there is no
  APU reset in the console, which only resets the CPU and PPU).
- Save states (step 9.3): the format is this build's own: a header with version 1 and a CRC-32, the
  CPU's snapshot a field at a time and each component's fields in a fixed order; nothing converts
  older states, and a change to any `state` function needs the version bumped. The sound is not
  saved (the resampler and filters restart at the same rate), so a load makes one seam in the
  audio. The mutation check found every field's omission caught but one: `sprite_zero_hit_pending_`
  (a flag that lives one dot) has no test, as nothing can set it from outside. Not modeled:
  states between versions, compression (a state is about 146 KB), and the host's buttons.
- The IRQ line's one-cycle delay (step 9.1): `cpu_interrupts_v2` 3-nmi_and_irq, 4-irq_and_dma and
  5-branch_delays_irq all took the IRQ one clock early when `run_dots` gave the CPU the line as the
  sources set it in the same cycle; given the line as of the previous cycle's end they all pass, as
  do 1 and 2, the nestest log and `ppu_vbl_nmi`. This is the ROMs' evidence only. They cannot say
  whether the real delay sits in the line or in when the APU's frame flag rises (the flag read at
  `$4015` is not delayed here), and it applies to every IRQ source (the APU, the DMC and the MMC3).
  The APU/IRQ-flag timing ROMs (`apu_test`, `apu_reset`) are not local to separate the two.
- LXA `#n` ($AB), step 9.1: the CPU library's unstable magic is configurable (its default `$EE`;
  the zeroed config qnes first passed gives 0). blargg's `instr_test-v5` test 03 ("ATX #n") expects
  A = X = n, which is magic `$FF`; `ricoh_2a03_config` sets it. This is the ROM's evidence, not a
  statement about every die; XAA (`$8B`) is marked untested (`?`) there and keeps the same value.
- Frontend audio (step 7.5): `miniaudio.h` v0.11.25 was copied, with the user's approval, from
  raylib's bundled copy on this machine (4,108,168 bytes; SHA-256 ac7af4de...cc55c89) and not
  downloaded; it was not compared with the upstream release, so its identity with it is not
  established. The license text is the one at the end of the file. The device is mono `f32` at
  48 kHz, the ring 8192 frames and the start 1600 (two frames), chosen for about 33 ms to start
  and room for a stalled frame, not measured against anything. Sound was checked headless, not by
  ear: a program that paces a console like the window does and feeds a real device for 20 s
  (contra) and 90 s (Mega Man 3) saw 0 underruns and 0 dropped samples, at 47,9xx samples a second
  and a peak of about 0.34. Known then: the timer's and the device's clocks drift apart (a few parts
  in 10,000 at most), which over a long run eventually gives a gap or drops some samples. Fixed
  (2026-12-25): with a device the emulation is paced by it, a frame running while fewer than 2400
  samples are queued (`AudioOutput::queued`, `audio_lead_samples`), and the stopwatch paces only
  without one. Checked headless as above, not by ear: 30 s of Mega Man 3 through a real device,
  0 underruns, 0 dropped, queue between 2400 and 3194 samples, 60.14 frames a second (the device's
  clock, not the nominal 60.0988). Not done: vsync (no portable wait in wxWidgets) and the window
  itself was not run. Machine > Mute and Volume (100, 75, 50, 25 %) exist (commit e5c0fdf); see ONBOARDING.
- APU mixer and resampling (step 7.4), from the wiki's APU Mixer page. Stated: the two nonlinear
  formulas and their constants, the pulse sum, the DMC's 0-127 range, the zero-group rule, the NES's
  90 Hz first-order high-pass and 14 kHz first-order low-pass (the Famicom's is a 37 Hz high-pass
  alone; here the NES's), the second-order low-pass above the audible range being unnecessary.
  Chosen, not stated: the exact formula and not the page's approximating tables (the tables'
  constants differ; the cost is a division per group per CPU cycle); the CPU clock 39,375,000 / 22
  = 1,789,772.7 Hz (the page does not give it; the blargg runner uses 1,789,773); box-filter
  resampling of the per-cycle mix (the page gives no resampling advice: it is simple and cuts
  what is above the sample rate only roughly, so the triangle's ultrasonic content, which the
  page mentions without a remedy, can alias at low rates); the filters as the usual one-pole
  forms run at the sample rate, not the CPU's, and not by cycle; no 442 Hz filter (not on the page).
  The optional external gate, blargg `apu_test`, is not run: the ROMs are not local, and a download
  needs the user's say-so. The mixer's absolute levels are not checked against hardware, only
  against the formulas.
- APU DMC and its DMA (step 7.3), from the wiki's APU DMC and DMA pages. Stated: the registers, the
  rate table (NTSC), the output unit's steps and its 8-clock wait with an empty buffer, the memory
  reader's address wrap and end of sample, `$4015`'s effects and the flag, the halt, dummy,
  alignment and get cycles, a load halting on a get cycle and a reload on a put cycle, a halt
  failing on a write cycle, the repeated reads of the halted CPU (visible at `$2007`, `$4015`,
  `$4016` and `$4017`), a controller seeing one read for a set of them, OAM DMA yielding the get
  to the DMC (2 cycles in the common case). Chosen, not stated: a get cycle is an even cycle number
  (the same parity that makes OAM DMA 513 or 514), a load's request comes 3 cycles after the
  `$4015` write (the page: the second APU cycle after it, the 3rd or 4th CPU cycle; the halt then
  waits for a get cycle); the output unit's timer starting at tick 1 with the period for index 0
  (428) and the shift register empty and silent, as the page gives no power-on values; the
  halting read counting as the controller's first clock and the CPU's own read after the DMA as
  the second, which is what makes one extra clock of the well-known bit deletion; the halted
  read at a DMC DMA being repeated for every cycle but the get, where the page lists 1 or 3 extra
  reads for `$4016` and 3 for `$2007` without the cycles. Done later (see the gate run below): a DMC
  DMA arriving during the OAM DMA's last cycles costs it 1 or 3. Not modeled: the aborted one-cycle DMAs of an explicit
  or implicit stop near a reload, the extra reload on RP2A03H and late G, the effect of a `$4011`
  write on the cycle of a step, what a `$4015` enable does when a sample is already playing
  (nothing here), the 2A07's and the RF Famicom's differences, and the IRQ flag's value at power-on
  (clear). The output has no mixer yet.
  The external gate was run on 2026-12-26 (blargg's `dmc_dma_during_read4` and `sprdma_and_dmc_dma`,
  from github.com/christopherpow/nes-test-roms, NTSC, through `qnes_blargg`; not committed): PASSED
  `dma_2007_write`, `dma_4016_read`, `read_write_2007`; "no result" for `dma_2007_read` and
  `double_2007_read` (they print their checksum, which blargg's framework does only when it does not
  match the one compiled in, with no verdict line; see the diagnosis below), and FAILED `sprdma_and_dmc_dma` and its `_512` form (a
  clock table and "Failed"). Diagnosed (2026-12-26): `sprdma_and_dmc_dma`: blargg's forum thread
  ("DMA operation in APU", post of Jun 2010) lists the table the ROM expects (rows 00-0F: 527 528
  527 528 527 526 525 526 525 526 ...) and the rules behind it: a DMC DMA adds 4 cycles normally, 3 on
  a CPU write, 2 on the `$4014` write or during the OAM DMA, 1 on its next-to-next-to-last cycle and
  3 on its last (the wiki's DMA page agrees, with 2 for the start cases). The model matched 15 of the
  16 rows; row 05, a DMC halt on the `$4014` write's own cycle, cost 4 where the thread says 2.
  Fixed: that halt becomes `with_oam`, and a DMC DMA inside an OAM DMA now runs its halt, dummy and
  alignment cycles as the OAM DMA's own, going on alone if the OAM DMA ends in them (1 or 3 cycles
  at its end, rows 204-207). Both sprdma ROMs now print "Passed" (`QNES_BLARGG_DIR` run, 6 of 8
  ROMs pass). `dma_2007_read` is not a failure: its source lists two valid results
  that depend on the CPU-PPU alignment at reset (`33 44`, checksum 159A7A8F, or `44 55`, 5E3DF9C4)
  and the ROM carries only the first checksum; the model prints `44 55` and 5E3DF9C4, the other
  valid one, so the checksum it prints is the pass. `double_2007_read` does deviate: its source lists
  four valid second lines (`22 44 55 66 77`, `22 33 44 55 66`, `02 44 55 66 77`, `32 44 55 66 77`,
  by alignment) for two `$2007` reads in consecutive cycles (an indexed load across a page); the
  model, which runs both reads in full, prints `33 44 55 66 77`. The wiki's PPU registers and
  programmer reference pages say nothing of back-to-back `$2007` reads (no minimum spacing, no
  ignored second read, no buffer corruption), so no rule can be chosen from them: it needs a
  source on the PPU's read timing (Visual2C02 notes or a forum thread) before anything is changed. Searched on
  2026-12-26: the wiki's DMA, PPU registers, PPU scrolling, open bus, APU DMC and tricky-to-emulate
  pages say only that `$2007` reads on adjacent cycles "may have unexpected behavior"; nothing
  explains the `$02`/`$32` buffer values or maps CPU-PPU alignments to the four outputs. Unread:
  Visual2C02 notes, Fiskbit's DMA test thread and the forum thread "SMB title screen woes". Skipped
  by the user: the model keeps its one fixed alignment, and `double_2007_read` stays "no result".
- The 2C07's OAM refresh (2026-12-26), from the wiki's PPU registers (OAMDATA, OAMDMA) and PPU OAM
  (Dynamic RAM decay) pages. Stated: the 2C07 refreshes OAM itself from 24 scanlines after NMI (241),
  scanlines 265 to 310, and OAM cannot be written then (so OAM DMA is limited to the start of vblank
  on PAL); sprite evaluation can never be fully disabled on the 2C07 and always starts 24 lines after
  vblank. Done: `Ppu::oam_refreshing`: on a PAL PPU a `$2004` write (OAM DMA's too) in lines 265-310
  is dropped. Chosen, not stated: whole lines (no page gives the dot the refresh starts on); it
  applies whatever `$2001` holds (the wiki's line is unconditional; the rendering-off remark on the
  PPU OAM page is about decay on the other lines); a dropped write leaves OAMADDR where it was, as a
  write during the picture does here. Not modeled: what OAMADDR and an OAMDATA read do during the
  refresh (the pages are silent; a read still returns the stored byte), the sprite evaluation the
  wiki implies for those lines (nothing on the overflow flag or sprite 0 is stated), the 6538's and
  Dendy's behavior (the pages do not say; no Dendy region exists). No test ROM has been run.
- The 2A07's DMC DMA (2026-12-26, not implemented): the wiki's APU DMC page says the 2A07 fixes the
  controller and PPU read conflict "by forcing DMA to halt on the first cycle of an instruction,
  which fetches an instruction opcode", while its DMA page says "The 2A07 fixes these extra read
  problems, but the mechanism is not yet understood", and that the CPU still reads on the halting
  cycle (OAM DMA from `$4000` sees the next opcode), joypad reads do not clock the other joypad, and
  it is not known whether the 2A07 has the aborted-DMA bugs. No stall count for the 2A07 is given.
  Implementing the APU page's wording would delay every DMC fetch to the next opcode fetch, a timing
  change of several cycles that the DMA page does not support, so it is not done; the rules of the
  APU DMC DMA entry above stand for the 2A07 too. Needs a measurement (a PAL test ROM, or a hardware
  note) before anything is chosen.
- OAM DMA (step 5.2): the wiki says the DMA is 513 or 514 cycles, 514 when the halt lands on the
  other half of the APU clock, and that this half is random at power-on and is not "odd or even CPU
  cycle". Here a write on an odd CPU cycle number (as `m6502_cycle_info_t::cycle` counts) takes 514.
  Not modeled: the halted CPU's repeated read (it is lost, so no side effects; the DMC DMA's are,
  see below), the `$2004` glitch for writes while rendering (the PPU ignores them
  without the address bump), what OAMADDR does beyond returning to where it began, and the 2A07's
  open bus oddity.
- The palette (step 4.4): the wiki's PPU_palettes gives RGB numbers only for the 2C03 and its
  relatives (3-bit DACs) and the 2C02's as picture files, so `rgb` is generated from NTSC_video's
  signal levels, phases, emphasis attenuation (its levels, not the 0.746 many emulators use) and
  YUV decoder; that page states no gamma, so none. Choices: black at `$1D`'s 0.312 V and white at
  1.100 V as its code does (so `$00` is `$626262`); saturation 2.0; no PAL swap of the emphasis bits
  (the wiki's order for PAL); no differential-phase error. Greyscale is ANDed into the pixel at
  its dot (the wiki states the AND for palette reads; for the output it is inferred from the 2C04
  text). Not run: comparing against the wiki's `2C02G_U_wiki.pal` file, which is not on this
  machine (a download needs the user's permission).
- Sprites (step 4.3), what the wiki leaves open or this does not model: the dots of the sprite
  fetches (6th and 8th of each 8, as the background's) and the dot of the hit (the dot after the
  pixel); the sprites are drawn from a compare of x with the sprite's X, not counters; a `$2004`
  write while drawing is ignored without the glitchy address bump, and a read then returns the byte
  at OAMADDR, not the evaluation's; the empty slots' first Y from sprite 63 and the secondary OAM's
  `$FF` read; OAMADDR that is not a multiple of 4 at dot 65 starts the evaluation there with no
  alignment (the sprite 0 flag only for the first 4 bytes); the evaluation after the flag is set
  (nothing it could change is looked at); the overflow flag's setting dot (the byte's dot, which the
  wiki does not give). Not run: blargg `sprite_hit_tests_2005.10.05` and `sprite_overflow_tests`,
  the optional gate, as the ROMs are not on this machine (a download needs the user's permission).
- Background fetch timing (step 4.1): each 2-dot fetch reads memory on its second dot, as the wiki
  says ("on the second dot the read is performed"). The pixel for screen column x is taken on
  dot x + 1; the wiki puts the first pixel at dot 4 and sprite 0 hit from dot 2, so step 4.3
  settled the hit (below). Mid-frame `$2000`-`$2007` accesses are step 4.2.
- PRG RAM on `Nrom` (2026-12-25): none, as on the real board; `$6000`-`$7FFF` is open bus. The blargg
  ROMs (NROM images) report there, so `qnes_blargg` wraps the board in `ReportRam`, which supplies
  8 KB where the board drives nothing. Checked on the 31 ROMs in `../nes-test-roms/`: the same results
  as with RAM in `Nrom`.
- What the reset signal does to `t`, `x` and `v` (step 3.4): the wiki's power-up page reads
  differently in its table and its text (`$2006`'s value "unchanged" against the internal reset
  clearing `t` and `x`). They are left as they were; settle with the PPU power-up tests. The same for
  the OAM and palette contents at power-on (zero here, random on hardware), the read buffer ($00
  here), and `$2006`/`$2005` writes in the ignored window after power-on.
- The buffer fill of a palette read (step 3.4) uses the address minus `$1000`, the nametable byte
  "underneath", as emulators do; the wiki pages fetched say only "the specified address". Check with
  blargg's `vram_access` test.
- NES 2.0 header (2026-12-24, from the wiki's NES 2.0 page): the loader reads the 12-bit mapper, the
  submapper and both ROM size forms. The page gives no rule for telling a damaged NES 2.0 header from
  an iNES one by file size, so a header with the marker is read as NES 2.0 and a short file is
  `truncated`. PRG RAM/NVRAM and CHR RAM/NVRAM sizes (bytes 10 and 11, `64 << n`) are read
  since 2026-12-25 into `Cartridge`, but no board uses them: boards keep their fixed 8 KB, and a
  battery flag still means the PRG RAM is saved; iNES 1.0's byte 8 is not read. Not read: console type (Vs., PlayChoice), misc ROMs and the default expansion device. Timing is read
  since step 10.6.1 (a Dendy ROM has no region to run in).
- Pacing: the window runs the emulation from the UI timer and the audio thread only drains a ring
  (frontend audio, above); pacing by the audio clock, or vsync, is not done.
