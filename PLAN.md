# qnes — Incremental Build Plan

## Purpose

Review-sized steps and test gates for building an NTSC NES emulator on the `mos65xx` CPU core. Follow
`AGENTS.md` for workflow. A turn adds one idea small enough to read in one sitting; split a step
further before implementing if it grows.

Scope: NTSC NES/Famicom, iNES (and later NES 2.0) cartridges, controllers, video, audio, the common
mappers. Out of scope until the end: PAL, Famicom Disk System, VS System, expansion audio, netplay.

## Status

Steps 0.1, 0.2, 1.1, 1.2, 1.3, 2.1, 2.2, 3.1, 3.2, 3.3, 3.4 and 3.5 are done (2026-12-23): `qnes_core` and `qnes_tests` build with strict warnings and CTest passes; `Cpu<Bus>` wraps the C CPU, `ricoh_2a03_config` makes it a 2A03, and a test runs it on a flat 64 KB bus; `parse_ines` reads an iNES image (NES 2.0 is rejected), NROM sits behind the mapper interface, and `CpuBus` is the CPU's memory map with open-bus reads. The nestest log matches over all 8,991 instructions (26,560 cycles, results `$02` and `$03` zero) when the optional ROM and log are given, and so does its PPU column against `Console`'s dot counter (3 dots per CPU cycle). The code was then converted from C17 to C++17 (the CPU library stays C). `Console` is the master clock that runs the CPU and counts the PPU's dots; `Ppu` counts the beam's dots, lines and frames, sets and clears the vblank flag, skips the odd-frame dot, and has `$2000`, `$2001` and `$2002` (with the I/O latch, the write toggle and the vblank race) behind `CpuBus`, drives the CPU's NMI line, and has the OAM, the `t`/`v`/`x` registers, the read buffer, the palette and the nametable RAM behind `$2003`-`$2007`, with the nametables placed by the cartridge's mirroring (horizontal, vertical, single-screen or four-screen); nothing is drawn yet. The blargg `ppu_vbl_nmi` gate has not been run (the ROMs are not on this machine, and the harness needs the `$6000` result protocol, which means PRG RAM on the board).

## Steps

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

- [ ] **4.1 — Background rendering:** Tile fetches, shifters, attribute bytes, fine X scroll and
  the `v` increments at the correct dots. **Gate:** A rendered frame from a hand-made CHR and
  nametable matches an expected pixel pattern.
- [ ] **4.2 — Scrolling edge cases:** Mid-frame `$2005/$2006` writes, the left-edge mask,
  rendering disabled. **Gate:** Tests on `v`/`t` after documented write sequences.
- [ ] **4.3 — Sprites:** Secondary OAM evaluation, 8×8 and 8×16 sprites, flipping, priority,
  sprite 0 hit, the eight-sprite overflow flag with its hardware bug. **Gate:** Sprite 0 hit timing
  test and a rendered frame; blargg `sprite_hit_tests` as the optional external gate.
- [ ] **4.4 — Palette and output:** The 64-color palette to RGB, emphasis bits, greyscale; a frame
  buffer owned by the caller. **Gate:** Palette tests.
- [ ] **4.5 — Image dump runner:** A frontend that runs N frames of a ROM and writes the last one as
  a PPM. The first way to see a game. **Gate:** Run a ROM, inspect the image by eye.

### 5. DMA, input and interrupts

- [ ] **5.1 — Controllers:** The `$4016/$4017` shift registers, strobe, open-bus upper bits.
  **Gate:** Strobe and read-out tests.
- [ ] **5.2 — OAM DMA:** `$4014` halts the CPU for 513 or 514 cycles through RDY and copies a page
  to OAM, starting on the right cycle parity. **Gate:** A cycle-count test for both parities.
- [ ] **5.3 — IRQ line:** The CPU's IRQ line is the OR of all sources, recomputed every cycle.
  **Gate:** A test with a fake source that raises and clears it.

### 6. Interactive frontend

- [ ] **6.1 — wxWidgets window:** An optional target in `frontend/` (`find_package(wxWidgets
  COMPONENTS core base)`, skipped with a message when wxWidgets is absent; 3.4.0 is installed on the
  development machine). A frame with a panel that draws the caller-owned frame buffer, scaled with
  nearest-neighbor, driven at 60 Hz by a timer, and a File > Open for a ROM.
  **Gate:** The frontend opens and displays a ROM's frames; the default build is unchanged.
- [ ] **6.2 — Input and menus:** Keyboard-to-controller mapping (key down and up events, not text
  input), pause/reset/quit, and a window-size choice. **Gate:** Keys drive the controller state a
  test ROM reads back.

### 7. Audio

- [ ] **7.1 — APU frame counter and length/envelope units; pulse channels.**
  **Gate:** Register and sequencing tests.
- [ ] **7.2 — Triangle and noise.** **Gate:** Output sequence tests.
- [ ] **7.3 — DMC and its DMA** (cycle stealing through RDY, including its interaction with
  controller and PPU reads). **Gate:** Sample-fetch timing tests; blargg `dmc_dma_during_read4` as
  the optional external gate.
- [ ] **7.4 — Mixer and resampling** to the caller's sample rate; frame counter IRQ.
  **Gate:** Mixer tests; blargg `apu_test` as the optional external gate.
- [ ] **7.5 — Audio in the frontend:** wxWidgets cannot stream audio (`wxSound` plays short WAV
  clips), so the frontend plays through miniaudio (decided; public domain or MIT-0). Add its single
  header under `frontend/third_party/` with its license text, after the user approves the download
  (name the file, source and size). Open a playback device with a data callback that only drains a
  lock-free sample ring (`ma_pcm_rb`); the emulation thread fills the ring and never runs in the
  callback. The core stays unaware of miniaudio and only fills a sample buffer.
  **Gate:** Sound plays without underruns on a test ROM; the default build still has no dependency
  beyond the compilers, and the frontend builds without miniaudio's backends being needed at link time
  beyond the platform's own audio frameworks.

### 8. Mappers

- [ ] **8.1 — UxROM (2), CNROM (3), AxROM (7).**
- [ ] **8.2 — MMC1 (1):** serial writes, mirroring and bank modes, PRG RAM.
- [ ] **8.3 — MMC3 (4):** bank registers, the scanline IRQ counter driven by PPU A12, PRG RAM.
  **Gate for each:** Unit tests on bank selection, plus a mapper test ROM where one exists
  (optional, external).
- [ ] **8.4 — Battery RAM persistence** through caller-supplied load and save of the bytes.

### 9. Accuracy and tooling

- [ ] **9.1 — CPU timing suites:** blargg `cpu_interrupts_v2`, `cpu_dummy_reads`, `instr_test-v5`,
  `instr_timing`. A failure here may be a CPU-core finding: report it, do not patch `../mos65xx`.
- [ ] **9.2 — PPU timing suites:** blargg `ppu_vbl_nmi`, `ppu_open_bus`, `oam_read`, `oam_stress`.
- [ ] **9.3 — Save states** using the CPU's snapshot API plus the rest of the console.
- [ ] **9.4 — Debugger hooks:** per-cycle bus trace callback and breakpoints/watchpoints for a
  frontend; consider reusing the `mos65xx-monitor` app.
- [ ] **9.5 — CI** (GCC, Clang, Apple clang, MSVC), strict warnings and sanitizers.

## Open decisions

- Whether the PPU/APU step before or after the CPU's access within a cycle (affects a few register-
  race tests). Provisional (step 2.2): the CPU's access first, then the cycle's three dots, decided in
  the one place `Console::tick`. The NESdev wiki gives 3 dots per CPU cycle but not where in the
  cycle the CPU samples, and says the alignment is one of three, fixed per power-up; so this is
  to be settled with the PPU timing test ROMs at step 3.3 (`ppu_vbl_nmi`) and recorded here.
- Which frame is odd at power-on, and the PPU's initial dot and line (step 3.1). The wiki states
  neither; the PPU starts at line 0, dot 0 (where the nestest log starts) in an even frame, so the
  first pre-render line to be shortened is the one that ends the first frame. Settle with a test ROM
  (`ppu_vbl_nmi`, step 3.3) and record it here.
- The PPU ignores writes to `$2000`, `$2001`, `$2005` and `$2006` for about 29,658 CPU cycles after
  power-on or reset. Not done in step 3.2: the wiki gives the cycle count, not a dot, and says the
  window ends at the pre-render line. Do it with a test ROM (blargg `ppu_vbl_nmi` or the power-up
  tests), with the power-on values the wiki calls random (the vblank flag starts clear here).
- The NMI pin's delay after the flag (step 3.3): the wiki says a status read on the dot before the
  flag rises, or on the same dot or the one after, keeps the NMI from firing, and one two or more
  dots after does not, without dot numbers or the CPU's alignment. It is modeled as a pin that rises
  2 dots after the flag (`Ppu::nmi_rise_delay`), so reads at (241,0), (241,1) and (241,2) cancel it.
  Settle with `ppu_vbl_nmi`, which needs a harness for blargg's `$6000` output (PRG RAM on the board,
  and downloading the ROMs, which needs permission).
- What the reset signal does to `t`, `x` and `v` (step 3.4): the wiki's power-up page reads
  differently in its table and its text (`$2006`'s value "unchanged" against the internal reset
  clearing `t` and `x`). They are left as they were; settle with the PPU power-up tests. The same for
  the OAM and palette contents at power-on (zero here, random on hardware), the read buffer ($00
  here), and `$2006`/`$2005` writes in the ignored window after power-on.
- The buffer fill of a palette read (step 3.4) uses the address minus `$1000`, the nametable byte
  "underneath", as emulators do; the wiki pages fetched say only "the specified address". Check with
  blargg's `vram_access` test.
- NES 2.0 header support and PAL: after step 9.
- Pacing and threads: step 6.1 runs the emulation from the UI timer; once audio exists (7.5), decide
  whether the audio ring fill level should pace the emulation instead, and whether it moves to its
  own thread. Decide with measurements at 7.5.
