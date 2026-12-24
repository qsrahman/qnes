# qnes — Incremental Build Plan

## Purpose

Review-sized steps and test gates for building an NTSC NES emulator on the `mos65xx` CPU core. Follow
`AGENTS.md` for workflow. A turn adds one idea small enough to read in one sitting; split a step
further before implementing if it grows.

Scope: NTSC NES/Famicom, iNES (and later NES 2.0) cartridges, controllers, video, audio, the common
mappers. Out of scope until the end: PAL, Famicom Disk System, VS System, expansion audio, netplay.

## Status

Steps up to 4.5, 5.1 to 5.3, 6.1, 6.2 and 8.1 to 8.5 are done (see the checkboxes; 2026-12-24). `qnes_core` and `qnes_tests` build with
strict warnings and CTest passes. The nestest log matches over all 8,991 instructions, cycle counts
and the PPU column included, when the optional ROM and log are given. The CPU, the bus, the PPU's
timing, registers, NMI, OAM, VRAM, mirroring, the background and sprites (into a color-number
frame, and into RGB), and NROM cartridges are in, with `qnes_dump` to write a frame as a PPM and `qnes`, a window that runs NROM ROMs
(keys, pause, reset and size).
The blargg `ppu_vbl_nmi` gate runs with `QNES_BLARGG_DIR` (the ten ROMs are kept outside the
repository): all 10 pass (`10-even_odd_timing` since 2026-12-24, see Open decisions).
`ONBOARDING.md` walks through what exists.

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
- [x] **8.5 — More boards.** `make_mapper` refuses any mapper but 0, 1, 2, 3, 4, 7, 66, 74 and 191, and a
  window shows "uses mapper N, or a size of one, that qnes does not run yet". A new board is a
  line in the table in `mapper.cpp` (the window and `qnes_dump` take its names and the list of
  numbers from there) and uses the helpers of `board.h`. Of the 33 ROMs in
  `roms/` two were refused after mapper 66; all load now:
  - **Mapper 66 (GxROM): done.** `Gxrom` in `discrete.h`, from the wiki's GxROM page: the register
    `xxPP xxCC` at `$8000`-`$FFFF`, bits 4-5 a 32 KB PRG bank and bits 0-1 an 8 KB CHR ROM bank,
    mirroring fixed by the header, no RAM. The wiki says it has bus conflicts without naming the
    type, so none are modeled (see Open decisions). Gate: 5 board tests and the board in the save
    state test (370 tests in all); mutations of the register's shifts, masks, wraps, range,
    saved fields and mapper number all caught (the missing PRG wrap only under ASan, which sees the
    out-of-range read; a redundant CHR-RAM test in `create`, as in `Cnrom::create`, is equivalent
    for a loaded image); and Doraemon and Dragon Power show their title screens and Gumshoe plays
    its demo, with the graphics changing by stage. Not run: a long play of any of them.
  - **Mappers 74 and 191: done**, as `Mmc3` with a rule for which CHR bank numbers are RAM
    (`Mmc3::chr_ram_page`). From the wiki's INES_Mapper_074 and _191 pages: 74 (Waixing; the
    43-393/43-406/860908C boards) redirects 1 KB CHR banks 8 and 9 to 2 KB of CHR RAM; 191 (Xianfeng,
    a Chinese translation of a Technos RPG) puts a 2 KB CHR RAM where the MMC3's CHR A17 is set, which
    with its 128 KB of CHR ROM is any bank number with bit 7 set. The pages do not say how a bank
    number maps onto the RAM, whether it is battery-backed, or the header's RAM size. Chosen: the
    low bit of a 191 number picks the 1 KB page (so `$80`, `$82`... are one page and `$81`, `$83`...
    the other); the RAM is not saved to the `.sav`; the iNES header needs nothing. The one 191 ROM
    here shows the choice matters and is supported by it: with no RAM its menu glyphs are garbage,
    and with `bank & 3` its menu's bottom labels disappear, while `& 1` draws them. Mapper 191's
    256 KB CHR form (submapper 1) has an outer bank register at `$90AA` that moves the fixed PRG banks
    and disables the RAM; it is not modeled, and such an image is refused. Gate: 3 board tests, a
    state test and the table test (388 tests in all); nine mutations of the bank sets, the page, the
    write path and the size checks all caught; the mapper 74 ROM plays a cutscene with Chinese
    subtitles and the 191 one gets past its credits to the game and its item menu (with a script
    tapping Start and A); frames and audio of the other 35 ROMs over 600 frames are identical
    to before. Not run: a long play of either, or a 256 KB 191 image.
  Only noted, at the owner's request, not started. Each board needs its own
  `state` function (step 9.3) and tests like the others, and `ONBOARDING.md` updated in the same
  change. Other boards (MMC2 and 4, MMC5, the Konami VRC family and so on) have no ROM here to
  test with and are not listed.

### 9. Accuracy and tooling

- [x] **9.1 — CPU timing suites:** blargg `cpu_interrupts_v2`, `cpu_dummy_reads`, `instr_test-v5`,
  `instr_timing`. A failure here may be a CPU-core finding: report it, do not patch `../mos65xx`.
  Done: `instr_test-v5` `official_only` and `all_instrs`, `instr_timing`, and `cpu_interrupts_v2`
  (all five) pass under `qnes_blargg`; `cpu_dummy_reads` shows "Passed" on screen (it is a CNROM
  ROM with no RAM at `$6000`, so the runner cannot read it; checked by rendering a frame with
  `qnes_dump`). The ROMs are outside the repo (the `instr_timing`, `cpu_interrupts_v2` and
  `cpu_dummy_reads` ones were downloaded, with the user's approval, from
  christopherpow/nes-test-roms into `../nes-test-roms/`). Two findings, both in the console and not
  the CPU core: `ricoh_2a03_config` sets the LXA magic to `$FF`, and `Console::run_dots` gives the CPU
  the IRQ line one cycle late (see the open decisions). Nothing in `../mos65xx` was changed.
- [x] **9.2 — PPU timing suites:** blargg `ppu_vbl_nmi`, `ppu_open_bus`, `oam_read`, `oam_stress`.
  Done: `ppu_open_bus`, `oam_read` and `oam_stress` (downloaded, with the user's approval, from
  christopherpow/nes-test-roms into `../nes-test-roms/`, 40,976 bytes each) pass under
  `qnes_blargg`; `ppu_vbl_nmi` passed but for `10-even_odd_timing`, which passes since the skip
  sees `$2001` 3 dots late (Open decisions). `oam_read` and
  `oam_stress` passed as they were. `ppu_open_bus` failed its test 3 until the PPU's I/O latch
  decayed (the one finding, in `Ppu`); the decay is 600 ms, the readme's figure, and the real
  value varies by console and temperature.
- [x] **9.3 — Save states** using the CPU's snapshot API plus the rest of the console.
  Done in the core: `Console::save_state` and `load_state` (see ONBOARDING, Save states). Not in
  this step: a frontend hook (Machine > Save/Load state, a file beside the ROM), which is the
  frontend's to add. Gate evidence: a program using everything saved at a point down a frame and
  loaded into a console run elsewhere runs identically to the console that saved it; the same
  when saved inside an OAM DMA or a DMC fetch; every board; refusal of a damaged file and of
  another cartridge's, with the console left as it was; and, outside the tests, 504 saves taken
  at random points of 300 frames of each of 28 of the games in `roms/` (the other five use boards
  not built) each loaded back, saved again to the same bytes and, at a quarter of the points, ran 3
  frames to the same pictures as the console that saved it.
- [x] **9.4 — Debugger hooks:** per-cycle bus trace callback and breakpoints/watchpoints for a
  frontend; consider reusing the `mos65xx-monitor` app.
  Done in the core: `Observer` (`include/observer.h`) on the console, and `Debugger` over it (see
  ONBOARDING, Debugger hooks). The monitor app is not reused: it is a Swift macOS app with its own
  64 KB machine whose cores link `../mos65xx` directly, so it cannot show a PPU, a mapper or the
  cartridge's address space; its design is what was followed (a breakpoint stops before the
  instruction, a watch is a range of read, write or both). Differences: a watchpoint stops at the
  end of the cycle, not the instruction, because the console is cycle-exact and a read-modify-write
  has two write cycles, and it counts every access reaching the bus (including DMA's and the
  dummy ones), leaving the filtering to the frontend. Not in this step: using it in the window
  (a debugger pane, a cycle trace view), a disassembler or trace formatting (the library has
  `m6502_disassemble` and `m6502_format_trace`), and PPU/APU register breakpoints other than by
  address. Gate evidence: 16 new tests (365 in all); sixteen mutations of the new code, each caught
  (a second one, on the first stop kept, needed a test added); a debugger that never hits changes
  no tick or dot in 100,000 cycles; blargg and nestest unchanged; the observer costs about 2% of
  a frame in Release (1752 to 1785 us on smb.nes).
- [x] **9.5 — CI** (GCC, Clang, Apple clang, MSVC), strict warnings and sanitizers.
  Written: `.github/workflows/ci.yml`, three jobs (see ONBOARDING). `build` is Release with
  `QNES_STRICT_WARNINGS` and the unit tests on Linux GCC, Linux Clang, macOS Apple clang and
  Windows MSVC; `sanitize` is Debug with `M6502_SANITIZE=ON` (ASan and UBSan, the first finding
  stops the run) on the first three; `frontend` builds the window on a Mac with Homebrew's
  wxWidgets. The CPU library is checked out beside this one, assumed to be `<owner>/mos65xx`.
  The ROM suites are not in CI (the ROMs are not in either repository, and none are downloaded).
  Run here: on Apple clang, the workflow's own Release commands in a side-by-side layout (strict,
  365 unit tests, no warnings) and the sanitizer build with the unit tests, nestest and the 21
  blargg ROM checks, clean but for the known `10-even_odd_timing` (no leak check: Apple's ASan has
  none). On GCC 14.4 and 16.2 in Docker (the `gcc` images, compiled by hand with CMake's flags, as
  the images have no CMake): strict Release and strict ASan+UBSan, 365 tests each, and with 14.4
  nestest and the 21 ROM checks, the same results as Apple clang. That run found two things, both
  fixed: GCC's `-Wconversion` rejected `Apu::peek_status` (a `uint8_t` OR-ed with `unsigned`
  literals), and GCC 16's `-Warray-bounds` flagged `vector::insert` in `test_dmc.cpp` (a false
  positive on a 15-element vector, avoided with a `reserve`). **Not run:** Linux Clang, MSVC, GCC
  13 (ubuntu-latest's), the frontend job with a clean Homebrew, and the workflow itself (neither
  repository has a remote yet), so the first run may still find warnings, MSVC's `/W4` the likeliest.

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
  audio are identical with and without the lag.
- The PPU ignores writes to `$2000`, `$2001`, `$2005` and `$2006` for about 29,658 CPU cycles after
  power-on or reset. Not done in step 3.2: the wiki gives the cycle count, not a dot, and says the
  window ends at the pre-render line. Do it with a test ROM (blargg `ppu_vbl_nmi` or the power-up
  tests), with the power-on values the wiki calls random (the vblank flag starts clear here).
- The NMI pin's delay after the flag (step 3.3): the wiki says a status read on the dot before the
  flag rises, or on the same dot or the one after, keeps the NMI from firing, and one two or more
  dots after does not, without dot numbers or the CPU's alignment. It is modeled as a pin that rises
  2 dots after the flag (`Ppu::nmi_rise_delay`), so reads at (241,0), (241,1) and (241,2) cancel it.
  `ppu_vbl_nmi` 02, 03, 04, 06, 07 and 08 agree with it (06 is the one that pins the 2 dots).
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
  every line; MMC3A and NEC "old": only on reaching 0 from above) and recommends neither; this is
  the new one. It says A12 must have been low for three M2 falls; here 9 PPU dots, measured from
  when the board first sees A12 low (it sees only the addresses the PPU fetches or `$2006` and
  `$2007` put on the bus, so up to a fetch late). `$C001` zeroes the counter (the wiki says both
  "clears" and "ORs to above 127"); the reload flag is then redundant and not kept. Not stated: the
  power-on values of any register, the PRG RAM on or off (here on, writable), what writes to a
  disabled RAM do (ignored), a bank number past the ROM (wraps). Mappers 118 and 119, the MMC6
  (RAM protection scheme, submapper 1) and the pirate variants are not boards here.
- MMC1 (step 8.2): the wiki gives no power-on value for the control register (only that the chip
  "seems to reliably" power on with the last bank fixed, and that this is "fragile"): `$0C`. It does
  not say what the PRG RAM does when disabled by bit 4 of the PRG register (MMC1B) nor what a bank
  past the ROM does: the RAM is kept on, banks wrap. PRG RAM is 8 KB, not the 32 KB it suggests for
  iNES images, and SXROM's RAM banking and SNROM's CHR-bit RAM disable are not modeled. The
  consecutive-write rule counts only the writes the board sees ("believed" to drop any write after
  any write on the previous cycle). MMC1A (mapper 155) and NES-EVENT (105) are not boards here.
- Latch boards (steps 8.1 and 8.5): bus conflicts are not modeled on mappers 2, 3, 7 and 66. The
  wiki: mapper 7 has none, emulators commonly have none for mapper 2, the original CNROM has
  AND-type conflicts but no default is given for mapper 3 without a submapper, and mapper 66 has
  conflicts of a kind the page does not give. Games that work with conflicts write the
  value the ROM holds, so they work without. A bank number past the ROM wraps and the power-on bank
  is 0: not stated. AxROM bit 4 clear is CIRAM A, as the wiki does not say which is which. NES 2.0
  submappers are read into `Cartridge::submapper`, but no board looks at it.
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
  and a peak of about 0.34. Known: the timer's and the device's clocks drift apart (a few parts in
  10,000 at most), which over a long run eventually gives a gap or drops some samples; the proper
  fix is to pace the emulation by the audio clock or to adjust the sample rate slightly, and it is
  not done here. There is no mute or volume control.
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
  reads for `$4016` and 3 for `$2007` without the cycles. Not modeled: a DMC DMA arriving during
  the OAM DMA's last cycles (1 or 3 cycles on the wiki; here the request waits for the next get
  cycle, which a request cannot make wait past the end), the aborted one-cycle DMAs of an explicit
  or implicit stop near a reload, the extra reload on RP2A03H and late G, the effect of a `$4011`
  write on the cycle of a step, what a `$4015` enable does when a sample is already playing
  (nothing here), the 2A07's and the RF Famicom's differences, and the IRQ flag's value at power-on
  (clear). The output has no mixer yet.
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
- PRG RAM on `Nrom`: 8 KB at `$6000`-`$7FFF` always, though a real NROM has none, because the blargg
  ROMs (NROM images) report through it. A board that has none would read open bus there.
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
  `truncated`. Not read: PRG RAM/NVRAM and CHR RAM/NVRAM sizes (boards keep their fixed 8 KB; a
  battery flag still means the PRG RAM is saved), timing (a PAL or Dendy ROM runs as NTSC, as with
  any ROM here), console type (Vs., PlayChoice), misc ROMs and the default expansion device. PAL
  itself: after step 9.
- Pacing and threads: step 6.1 runs the emulation from the UI timer; once audio exists (7.5), decide
  whether the audio ring fill level should pace the emulation instead, and whether it moves to its
  own thread. Decide with measurements at 7.5.
