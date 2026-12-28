# Onboarding

A walk through the code as it exists. It changes with the code; what is planned is in `PLAN.md`.
Everything is C++17 in `namespace qnes`; only the CPU library (`../mos65xx`) is C.

## Files

| File | What it holds |
|---|---|
| `.github/workflows/ci.yml` | The CI jobs: a strict Release build and the unit tests on four compilers, the same under ASan and UBSan, and the window on a Mac |
| `include/cpu.h` | Names `Cpu<Bus>`, `Access` and `Tick` from `m6502.hpp`, the C++ wrapper that ships with the CPU library |
| `include/region.h` | `Region` (`ntsc`, `pal`), which `Console`, `Ppu` and `Apu` are built with; only `Ppu` reads it so far |
| `include/palette.h`, `src/palette.cpp` | `rgb(entry)`: the 512-entry RGB table (color number and emphasis), made from the NTSC signal |
| `include/ppu.h`, `src/ppu.cpp` | `Ppu`, the 2C02's frame timing, registers `$2000`-`$2007`, NMI pin, OAM, address space, background and sprites |
| `include/console.h`, `src/console.cpp` | `Console`, the master clock that owns and advances the machine |
| `include/irq_source.h` | `IrqSource`, what an IRQ-raising device implements for `Console::add_irq_source` |
| `include/controller.h` | `Controller`, a standard controller's shift register, and the `button::` bits |
| `include/apu.h`, `src/apu.cpp` | `Apu`: the frame counter, `$4015` and `$4017`; the channels `Pulse`, `Triangle`, `Noise` and `Dmc`; the shared `LengthCounter` and `Envelope`; the mixer, `Resampler` and `OutputFilter` |
| `include/cpu_bus.h`, `src/cpu_bus.cpp` | `CpuBus`, the CPU's memory map |
| `include/qnes.h`, `src/qnes.cpp` | The library's version string and `ricoh_2a03_config` |
| `include/ines.h`, `src/ines.cpp` | The iNES loader and the `Cartridge` it fills |
| `include/observer.h` | `Observer`, what a debugger gives the console to call: `BusAccess` for each access that reaches the bus (and which `Master` made it) and `CycleEvent` at the end of each cycle |
| `include/debugger.h`, `src/debugger.cpp` | `Debugger`, an `Observer` with breakpoints, watchpoints and a per-cycle trace callback |
| `include/state.h`, `src/state.cpp` | `StateIo`, which saves or loads a component's fields, the state file's frame (header, length, CRC-32), and the cartridge check |
| `include/mapper.h`, `src/mapper.cpp` | `Mapper`, the interface of a cartridge board, and the table of boards (number, name, `create`) behind `make_mapper`, `board_name` and `supported_mappers` |
| `include/board.h`, `src/board.cpp` | `Board`, the base class of every board (the page tables, PRG RAM, CHR RAM, `map_prg` and `map_chr`), `BoardOf<Derived>`, which makes a board, and the memory sizes and addresses |
| `include/nrom.h`, `src/nrom.cpp` | Mapper 0 (NROM) |
| `include/mmc1.h`, `src/mmc1.cpp` | Mapper 1 (MMC1) |
| `include/mmc3.h`, `src/mmc3.cpp` | Mapper 4 (MMC3), with its scanline IRQ counter, and mappers 74 and 191, which are it with 2 KB of CHR RAM in some bank numbers |
| `include/discrete.h`, `src/discrete.cpp` | Mappers 2, 3, 7, 11, 34, 66, 71, 79, 140, 148 and 180 (`Uxrom`, `Cnrom`, `Axrom`, `ColorDreams`, `Bnrom`, `Gxrom`, `Camerica`, `Nina006`, `Jf11`, `Sa008a`, `Uxrom180`) |
| `tests/test_main.cpp` | The test program's `main`, which runs every registered test, and the version and flat-bus tests |
| `tests/test_controller.cpp` | The controller and its ports |
| `tests/test_cpu_bus.cpp` | The memory map's tests |
| `tests/test_console.cpp` | The console clock's tests |
| `tests/test_ppu_timing.cpp` | The PPU's frame timing and odd-frame skip tests |
| `tests/test_ppu_status.cpp` | The PPU's `$2000`-`$2002` registers, the vblank flag and race, and the NMI pin tests |
| `tests/test_ppu_ports.cpp` | The PPU's OAM, scroll, address and data port tests, and the palette |
| `tests/test_palette.cpp` | The RGB table and how greyscale and emphasis reach the frame |
| `tests/test_ppu_mirroring.cpp` | The PPU's nametable mirroring tests |
| `tests/test_ppu_sprites.cpp` | The sprites: a `Rig` loading OAM, patterns and palette through the ports, whole frames against a reference, the evaluation, the overflow bug, sprite 0's hit, `$2004` while drawing |
| `tests/test_ppu_background.cpp` | The background: whole frames against a reference lookup, and the dots at which `v` steps |
| `tests/test_ppu.h` | The helpers those four share: `run` (a trace of the flag's edges), `at` (a PPU moved to a position, past the write-ignore window) and `set_address` |
| `tests/test_ines.cpp` | The loader's tests |
| `tests/test_mapper.cpp` | NROM's tests, through the `Mapper` interface, and the table of boards |
| `tests/test_mmc3.cpp` | MMC3 banking, RAM, the IRQ counter and its A12 filter, and the counter against the PPU's own fetches; the CHR RAM of mappers 74 and 191 |
| `tests/test_mmc1.cpp` | MMC1, through the `Mapper` interface, and the console's `cpu_cycle` calls |
| `tests/test_discrete.cpp` | UxROM, CNROM, AxROM, GxROM and the SA-008-A, through `make_mapper` |
| `frontend/dialogs.h` | `show_controls` and `show_about`: the Controls and About dialogs, drawn from data the frame gives them |
| `frontend/toolbar_icons.h` | `make_icon`: the toolbar's pictures, drawn as vectors with `wxGraphicsContext` on a transparent bitmap in the system's text color (no image files) |
| `frontend/colors.h` | The colors the frontend's own drawing shares: `secondary_text` (the text color part of the way to the background, since the system's gray is too faint on a light window), `changed_color` (amber, darker on a light window) and `blend` |
| `frontend/status_strip.h` | `StatusStrip`: the window's status bar, a hand-painted `wxPanel` (game name with the board and region dimmed; message in its place; a colored dot for running, paused or stopped; fps; sound), which holds no emulation state. `Frame::update_state_field`, `update_status` and `update_sound` feed it; the strip is hidden in full screen |
| `frontend/debug_pane.h` | `DebugPane`: the debugger's wxWidgets window, which holds no emulation state |
| `frontend/symbols.h` | `Symbol`, `SymbolTable`: names for CPU addresses from a Mesen label file (`load_mlb`), looked up by address (`name_of`, `label_at`) or name (`find`); no wxWidgets |
| `frontend/debug_view.h` | `cpu_snapshot`, `cpu_flags`, `disassemble`, `between_instructions`, `TraceLog`, `format_hex_row`, `hex_row_layout`, `space_extent`, `palette_colors`, `pattern_table_image`, `nametables_image`, `scroll_position`, `nametable_tile_text`, `mirroring_name`, `sprite_info`, `sprite_sheet_image`, `sprite_text`, `name_addresses` and the address, range and watchpoint text: what the debugger pane shows and reads, with no wxWidgets in it |
| `frontend/keypad.h` | `Keypad`: which keys are down and the buttons they make, with no wxWidgets in it |
| `frontend/save_files.h` | `SaveFiles`: the names of the files beside a ROM (`.sav`, `.state1` to `.state10`, `.resume`) and reading and atomic writing of them, with no wxWidgets in it |
| `tests/test_irq.cpp` | The IRQ line as the OR of fake sources, and the CPU taking it |
| `tests/test_apu.cpp` | The frame counter's steps and flag, `$4015`/`$4017`, the pulse channels' length, envelope, sweep and waveform, and the triangle and noise |
| `tests/test_dma.cpp` | OAM DMA: its length by parity, the copy, the resume |
| `tests/test_dmc.cpp` | The DMC's registers, reader and output unit, and its DMA on the console's clock |
| `tests/test_debugger.cpp` | The observer's accesses and cycle events, the breakpoints and the watchpoints, and that an idle debugger changes nothing |
| `tests/test_state.cpp` | `StateIo`, the state file, and the console and every board saved and loaded back (with helpers that compare two consoles' bus traffic cycle by cycle and make a console run to another point to load into) |
| `tests/test_mixer.cpp` | The mixer's levels, the resampler's means, the output filters, and samples from the `Apu` and the console |
| `tests/test_fuzz.cpp` | Seeded fuzzing of the iNES parser, the boards and the state loader (see the list of tests; `QNES_FUZZ_SCALE` and `QNES_FUZZ_SEED` in the environment make a deeper or different run) |
| `tests/test_save_files.cpp` | `SaveFiles`: the names, and reading and writing on a scratch folder (the test target includes `frontend/` for the header) |
| `tests/test_symbols.cpp` | The label file, lookup, address fields and named operands |
| `tests/test_debug_view.cpp` | The registers line and the disassembly (the test target includes `frontend/` for the header) |
| `tests/test_keypad.cpp` | `Keypad`, and keys reaching a program through the controller (the test target includes `frontend/` for the header) |
| `frontend/CMakeLists.txt`, `frontend/main.cpp` | `qnes`, the optional wxWidgets window |
| `frontend/audio.h`, `frontend/audio.cpp` | `AudioOutput`: plays the APU's samples through miniaudio; the only file that includes it |
| `frontend/third_party/` | `miniaudio.h` (v0.11.25, public domain or MIT-0) and `miniaudio-LICENSE.txt` |
| `frontend/qnes.icns` | The app's icon (a pixel-art game pad on a rounded square), copied into the macOS bundle's Resources and named by `MACOSX_BUNDLE_ICON_FILE`; a generated file, kept in the repository |
| `tools/make_icon.py` | Draws the icon with Pillow and runs macOS's `iconutil` to write `frontend/qnes.icns`; `--png FILE` writes the 1024 px picture only. Not part of any build |
| `tools/dump.cpp` | `qnes_dump [--region ntsc|pal] rom.nes frames out.ppm`, the image dump executable (always built) |
| `tests/nestest.cpp` | The optional nestest runner, its own executable |
| `tests/blargg.cpp` | The optional runner for blargg's test ROMs, its own executable |
| `tests/test_common.h` | The `CHECK` macro, the `board()` helper that builds an NROM board around a program, and the `TEST` macro and the registry |

`CMakeLists.txt` builds `qnes_core` (a static library, linked to the sibling `m6502` CPU library) and
`qnes_tests`. Both languages are enabled because `m6502` is C and asks every consumer for `c_std_17`.
Nothing else is built yet.

## The CPU

### `Cpu<Bus>` (`include/cpu.h`)

`cpu.h` only brings `mos65xx::Cpu`, `Access` and `Tick` into `namespace qnes`; the wrapper itself, and its tests, are `include/m6502.hpp` in the `mos65xx` checkout (see its `ONBOARDING.md`). `Bus` is any type with `read(address, Access)` and `write(address, value, Access)`, and optionally `peek(address)`. The CPU does one bus access per tick through them, so the bus is where the console's memory map sits. The bus is held by reference, and must not throw.

### `ricoh_2a03_config` (`src/qnes.cpp`)

Returns the CPU library's config with `decimal_disabled` set, which makes it a Ricoh 2A03: ADC and
SBC (and the unofficial RRA, ISC and ARR) work in binary whatever the D flag says; and with
`unstable_magic` at `$FF`, which makes LXA `#n` ($AB) load `n` into A and X, as blargg's
`instr_test-v5` expects. Pass it to the `Cpu` constructor.

`version` returns the CMake project version, which the build passes in as the `VERSION` macro.

## The loader (`src/ines.cpp`)

### `parse_ines`

Takes the bytes of an iNES or NES 2.0 file (a `std::vector<std::uint8_t>`) and fills a `Cartridge`
with the mapper number (12 bits wide, for NES 2.0), the submapper, the mirroring, the battery flag,
and copies of the trainer, PRG ROM and CHR ROM. The
cartridge owns its bytes, so the file's buffer can be dropped. It does no file I/O.

It checks, in this order: that there are 16 bytes, the `NES` + `$1A` magic, that PRG size is not zero,
and that the file is long enough for the trainer, PRG and CHR the header declares. Bytes after the CHR
ROM are ignored. Bits `$0C` of byte 7 equal to `$08` mark an NES 2.0 header, which changes three
things: the mapper's top four bits and the submapper come from byte 8; a ROM size is a count of units
whose top four bits are in byte 9, or, when those are `$F`, `2^E * (2M + 1)` bytes from the size
byte as `EEEEEEMM` (`nes2_size`, which caps `E` so that the sizes cannot wrap); and the junk-bytes
rule below does not apply. Byte 12's low two bits are the `timing` of an NES 2.0 header (`Timing::ntsc`, `pal`, `multiple`, `dendy`; iNES has none and is NTSC), and `region_of(timing)` gives the `Region` a console should be built with: NTSC and PAL as they are, NTSC for `multiple`, and nothing for `dendy`, which the console does not have. Bytes 10 and 11 of an NES 2.0 header give `prg_ram_size`, `prg_nvram_size`, `chr_ram_size` and `chr_nvram_size` in bytes (`nes2_ram_size`: none for a nibble of 0, else `64 << n`; the low nibble is the volatile RAM, the high one the battery-backed); an iNES header has no such field and leaves them 0. No board reads them yet. The console type of an NES 2.0 header is not read. The output is written only on success, by moving a finished `Cartridge` into it.

Two header details are easy to miss. A CHR size of 0 means the board has CHR RAM: `chr_ram` is set and
`chr` is empty (so for NES 2.0 too: a declared CHR RAM size is not read). In an iNES header the
upper mapper nibble comes from byte 7 only when bytes 12 to 15 are zero, because
old tools wrote text such as "DiskDude!" there. The four-screen flag overrides the vertical bit.

### `CpuBus` (`src/cpu_bus.cpp`)

The CPU's memory map, written as the `Bus` of a `Cpu<CpuBus>`. It owns the 2 KB of RAM and a byte for
the data bus, and refers to the cartridge's `Mapper`. `read` and `write` choose by address:

| Address | Read | Write |
|---|---|---|
| `$0000`-`$1FFF` | RAM at `address & $7FF` | RAM at `address & $7FF` |
| `$2000`-`$3FFF` | `Ppu::read_register(address & 7)` | `Ppu::write_register(address & 7, value)` |
| `$4016`, `$4017` | The controller in port 1 or 2 (`Controller::read`) in bit 0, the bus in bits 7-5 | `$4016` bit 0 is the strobe of both controllers |
| `$4015` | `Apu::read_status` (clears the frame flag), bit 5 from the bus, which it does not load | `Apu::write` |
| `$4000`-`$4013`, `$4017` | `$4017` reads as the controller above; the rest, open bus | `Apu::write` |
| the rest of `$4000`-`$401F` | I/O: open bus | ignored here; `Console` sees `$4014` |
| `$4020`-`$FFFF` | `Mapper::cpu_read`, or open bus if it answers nothing | `Mapper::cpu_write` |

Open bus is one byte, `data_bus_`: a read that something drives loads it with the value, and a read
of nothing returns it unchanged. A write loads it with the written value too, wherever it goes. (The
wiki's open bus page does not say that for writes; the CPU does drive the bus then, so it is
modeled, and the blargg tests will tell.) This is also why `LDA $5000` reads `$50`: the operand
fetch of the address's high byte was the last access. A read of the PPU returns the PPU's own I/O
bus latch, not the CPU's, and that value then goes onto the CPU's bus; the unused I/O addresses return the
CPU's latch. RAM starts as zero, though the real RAM's contents are undefined. The access kind is ignored, so dummy
reads reach the bus as they should. `peek(address)` is a read with no effects, for a debugger or a
test that watches memory (the blargg runner reads `$6000` with it): RAM and the cartridge answer, and
everything else, the PPU's registers included, returns the data bus without touching anything.

The controllers (`controller.h`): `CpuBus` owns two `Controller`s, reached with `controller(port)`
(and `Console::controller(port)`); the caller sets the held buttons with `set_buttons`, a mask of
`button::` bits in the order of the serial reads (A, B, Select, Start, Up, Down, Left, Right). A write
to `$4016` sets the strobe of both from bit 0 (bits 1-2, the expansion port's latches, are ignored;
`$4017` writes are the APU's). While the strobe is high the register follows the
buttons and a read gives A without shifting; after it falls a read gives the next bit and shifts a 1
in behind, so a ninth read and on give 1, as official controllers do. A read of `$4016` or `$4017`
is that bit 0 with bits 4-1 clear (a standard controller drives only D0) and bits 7-5 from the data
bus, then the value goes on the bus. The wiki's other bits (the Famicom's expansion port, the
Zapper's, the microphone) are not modeled. A DMC DMA that halts the CPU on a read of `$4016` or
`$4017` repeats the read (see `Console`): the controller then clocks twice for one CPU read.

### `Ppu` (`src/ppu.cpp`)

So far the frame's timing and three registers. `tick` runs one dot and moves the beam, which is a `scanline` (0 to
261) and a `dot` (0 to 340), numbered as on the wiki. Lines 0-239 are visible, 240 is idle, 241-260
are vblank and 261 is the pre-render line. The `vblank` flag is set by the tick that reaches line
241, dot 1 and cleared by the one that reaches line 261, dot 1, 6820 dots later.

The `Ppu` takes a `Region`. NTSC is as above. PAL (`Region::pal`) has 312 lines, `frame_lines()`, so the pre-render line is 311 and the flag falls there 70 lines (23,870 dots) after it rose, and the frame is 106,392 dots with no odd-frame skipped dot (the skip is NTSC only; `odd_frame_` still toggles). The static `lines_per_frame` and `pre_render_line` stay the NTSC values. That the flag falls at dot 1 of the pre-render line, 311, on PAL is from the wiki's "PAL video" page. The pixel's emphasis bits are exchanged on PAL (`store_pixel`: the mask's bit 5 is green, bit 6 red), so `frame()` entries mean the same in both regions; `rgb` itself is the NTSC table for both. PAL's border is also in `store_pixel`: the top line and the left and right 2 pixels are stored as `$0F` (black) whatever the backdrop, mask or rendering state (wiki "PAL video", "PPU rendering"); NTSC has none.

The odd-frame skip: when the frame the beam is about to enter is odd and rendering is on, the tick at
line 261, dot 339 lands on line 0, dot 0, so dot 340 of the pre-render line is never run and the
frame is 89,341 dots instead of 89,342. The switch it reads is `$2001` bit 3 or bit 4 as it was
`skip_mask_lag` (3) dots before, which `skip_mask` gives from `mask_`, `mask_before_` and the dot of
the last write, `mask_written_`: blargg's `10-even_odd_timing` passes only with that lag, for
turning rendering on and off alike. `rendering_enabled` is the plain bit 3 or 4 (`rendering_now`
adds that the beam is on a visible or the pre-render line, where the PPU uses `v` and the OAM
itself). The initial position (line 0, dot 0) and an even first frame are provisional; the wiki does
not state them (see the open decisions in `PLAN.md`).

The registers are reached through `read_register` and `write_register` with the number 0-7; `CpuBus`
passes `address & 7`, which is the repeat of the eight every 8 bytes up to `$3FFF`.
- `$2000` and `$2001` keep the byte written (`ctrl`, `mask`). `$2000` bit 7 enables the NMI and
  bits 1-0 go to `t`, bit 3 and 5 pick the sprites' table and height; `$2001` bits 1-4 show the
  left edge of the background and the sprites and turn each on. Their other bits do nothing yet.
- `$2002` is the status. A read returns the vblank flag in bit 7 and the I/O bus latch's low five bits
  in bits 4-0, puts the flag (bits 7-5) onto the latch, clears the flag and clears the write toggle.
  Bits 6 and 5 are the sprite 0 hit and the overflow (see Sprites below). A read does not clear
  them, and drops the NMI pin.
- The I/O bus latch (`io_bus`) is loaded by every register write, `$2002`'s included, and is what a read of
  a write-only port returns. Each of its bits is 0 if it has not been set to 1 for `io_decay_dots`
  (600 ms of dots): `drive_io_bus` puts bits on it and stamps the 1s with `dots()` in
  `io_refreshed_`, and `decay_io_bus` (at the start of every read) clears the stale ones, so nothing
  runs per dot. A write drives all 8 bits; a read of `$2004` or of `$2007` below the palettes drives
  all 8, a palette read drives bits 5-0, and a `$2002` read drives bits 7-5 only.
- The write toggle (`write_toggle`, "w") is flipped by each write to `$2005` and `$2006`, and cleared
  by a `$2002` read.
- The write-ignore window: after power-on or `reset`, `write_ignore_` counts `window_dots()` (the
  pre-render line's dots, less 1) down in `tick`, and while it is above 0 a write to `$2000`, `$2001`,
  `$2005` or `$2006` only loads the I/O latch: no register, `t`, `v`, fine X or toggle changes. `$2003`,
  `$2004` and `$2007` are not covered. `write_ignore_dots` reads it and `end_write_ignore` ends it at
  once (for tests and callers that skip the first frame). The counter is in the state file.
- `$2003`/`$2004` (OAM): `$2003` sets `oam_addr`; a `$2004` write stores at it and adds 1 (wrapping at
  256); a `$2004` read returns the byte there and leaves the address alone. The 256-byte OAM stores the
  third byte of each sprite whole, but a read returns it with bits 2-4 clear, as the hardware does.
  While the picture is drawn (lines 0-239 and 261, rendering on) a write changes nothing, where the
  hardware also bumps the address in a glitchy way (not modeled), a read on dots 1-64 returns $FF
  as the secondary OAM is being cleared, and `oam_addr` is 0 on dots 257-320. A read on other dots
  returns the byte at `oam_addr` as usual, where the hardware shows the evaluation (not modeled).
  On a PAL PPU (the 2C07) a write is also dropped, with `oam_addr` unmoved, in lines 265-310
  (`Ppu::oam_refreshing`): the PPU refreshes OAM itself from 24 lines after NMI and OAM cannot be written,
  which is also why PAL's OAM DMA must come early in vblank (the wiki's PPU registers and PPU OAM pages).
  Whole lines, since the pages give no dot; whatever `$2001` holds; no other effect of the refresh
  (reads, the evaluation it implies) is modeled, nor is Dendy (no region for it).
- `$2000` also copies its bits 1-0 into `t` bits 11-10. `$2005` and `$2006` fill `t` (15 bits), `x`
  (`fine_x`, 3 bits) and `v` as the wiki's scrolling page lists: `$2005` first write: `x` = bits
  2-0, `t` 4-0 = bits 7-3; second: `t` 14-12 = bits 2-0, `t` 9-5 = bits 7-3. `$2006` first write:
  `t` 13-8 = bits 5-0 and `t` bit 14 cleared (bits 7-6 unused); second: `t` 7-0 = the byte, then `v` = `t`
  at once (the hardware does it a dot or so later).
- `$2007` reaches the PPU's address space with `v & $3FFF`, and adds 1 or 32 (`$2000` bit 2) to `v`,
  15 bits, after each access. A read below `$3F00` returns the read buffer, then refills it from
  the address; a read at `$3F00` and up returns the palette entry at once, with the latch in bits
  7-6 and (with `$2001` bit 0, greyscale) the entry ANDed with `$30`, and the buffer takes the byte
  at the address minus `$1000` (the nametable "underneath"; the wiki pages I read do not give this
  address, it is the commonly implemented one). Writes do not touch the buffer.
- Every access of `memory_read`/`memory_write`, and the second `$2006` write, tells the cartridge the
  address on the PPU bus and the dot (`Mapper::ppu_address`), for boards that watch address line A12.
- The address space (`memory_read`/`memory_write`): `$0000`-`$1FFF` is the cartridge's `ppu_read` and
  `ppu_write`; `$2000`-`$3EFF` is nametable RAM, `$3000`-`$3EFF` repeating `$2000`-`$2EFF`, with the
  four 1 KB tables placed by `nametable_index` as the cartridge's `mirroring()` says, asked at each
  access because a mapper can change it (see below); `$3F00`-`$3FFF` is 32 bytes of palette (6 bits each) repeated, with entries
  `$10`, `$14`, `$18` and `$1C` being `$00`, `$04`, `$08` and `$0C`.
- Nametable mirroring (`nametable_index`): the table number is address bits 11-10, and the page of
  the 4 KB `vram_` it lands in is `horizontal`: bit 11 ($2000=$2400, $2800=$2C00), `vertical`:
  bit 10 ($2000=$2800, $2400=$2C00), `single_low`/`single_high`: page 0 or 1 for all four, and
  `four_screen`: the table number, so all four are their own. The console has only two tables;
  the other two of `vram_` exist for four-screen boards, whose cartridge supplies them. The offset
  within the 1 KB, attribute bytes included, is kept. (The wiki's mirroring page is in diagrams;
  the layouts come from its iNES page's wiring: bit 0 set wires CIRAM A10 to PPU A10, which is
  vertical.) A mapper's change of arrangement moves the wiring and leaves the memory as it is.

### `rgb` (`src/palette.cpp`)

The wiki gives no RGB table for the 2C02, so the table is computed once, on first use, from the
NTSC video page's numbers. A pixel is 12 samples of the signal: the terminated voltage levels of
its luma column (low and high), a hue that is high for 6 of 12 samples at the phase of its number
(hue 0 always high, 13 always low, 14 and 15 the level of `$1D`). The samples are summed into Y, U
and V (levels normalized between `$0F`'s voltage and `$20`'s, chroma times 2) and converted with the
page's YUV-to-RGB constants. Emphasis swaps the samples where the wave of `$C` (red bit), `$4`
(green) or `$8` (blue) is high to the page's attenuated levels. No gamma, and the same table for
every region: PAL's swap of red and green is done before it, in `Ppu::store_pixel`, and the 2C07's own colors are not generated. The whole of it is one profile
(the page's own example code, which other palettes' black levels and saturations differ from).

Sprites (`evaluate_sprites`, `fetch_sprite` and `draw_pixel`; the wiki's sprite evaluation page).
With rendering on, on each visible line:
- Dots 1-64 write `$FF` into the 32-byte `secondary_oam`, one byte per 2 dots. From dot 65 an odd
  dot reads a byte of OAM and the even dot after acts on it, starting at `oam_addr` (the wiki: the
  value at dot 65). A sprite is in range if line - Y is 0-7 (0-15 with `$2000` bit 5); its 4 bytes
  are copied, and it is sprite 0 if it was the first byte-quad read. The line N it is found on is
  the one before the line it is drawn on, as Y is one less than its top line.
- With 8 found, the search for a ninth runs with the hardware's bug: it reads a byte as a Y position;
  if it is not in range, both the sprite and the byte within it move on by one (the byte wrapping
  without carry), so it looks at tile, attribute and X bytes of later sprites. The first in range
  sets `sprite_overflow`, and the rest of the line is not looked at. The flag is cleared on dot 1
  of the pre-render line, with the hit's.
- Dots 257-320 fetch 8 slots of 8 dots, with a read on the 6th (low plane) and 8th (high plane) dot
  of each, the wiki giving the order and the 2-dot length but not the dots. A slot with no sprite
  fetches tile `$FF` and is transparent, as is every slot on the pre-render line. 8x8 takes the
  table from `$2000` bit 3; 8x16 takes it from the tile's bit 0, the halves tile `& $FE` and one
  more. Vertical flip counts the row from the bottom; horizontal flip reverses the plane bytes.
- `draw_pixel` takes `sprite_pixel`, the first slot whose 8 columns cover x with a non-zero pixel,
  and `background_pixel` (both a `Layer`: pattern, palette, and for a sprite `behind` and `zero`),
  compares them by the priority table, and uses palette `$10` + 4 times the attribute's palette
  bits + the pixel. The sprite columns x < 8 are hidden unless `$2001` bit 2 is set. A hit needs
  sprite 0's pixel (slot 0 holding sprite 0) and the background's both non-zero, at x != 255, with
  both layers on, whatever the priority; the flag goes up on the dot after the pixel's (a choice;
  the wiki gives "starting at this pixel" and the image starting at dot 2).
- A `Ppu` made without a cartridge (`Ppu ppu;`) has an empty socket: pattern table reads are 0 and
  writes are lost. `Console` gives it the real one.
- The vblank race: a `$2002` read when the PPU is on line 241, dot 0 (the dot before the flag
  rises) returns it clear and the flag is then never set that frame (`vblank_suppressed_`). Reads
  on the next dots find it set, return it and clear it as usual (the NMI is below). Which
  dot a CPU read sees depends on the order inside `Console::tick`, which is provisional.
- The NMI pin (`nmi_line`) is true while the flag and `$2000` bit 7 are both set. It rises
  `nmi_rise_delay` (2) dots after the flag, so a status read within the dots the wiki says suppress
  the NMI (the dot before the flag, and the same and the next) clears the flag and the pending pin
  together, and a read two or more dots after finds the pin up and only takes it down, too late for
  the CPU, which has latched the edge. Setting bit 7 while the flag is up raises the pin at once;
  clearing it drops it; the pre-render clear and `reset` drop it. The 2 dots are the wiki's
  relative wording turned into a delay, which blargg's `ppu_vbl_nmi` 06 agrees with (see `PLAN.md`).
  `Console` hands the pin to the CPU's NMI line after each dot, and the CPU's poll at the end of
  the same cycle sees it; the CPU library does the edge detection.
- `reset` (the button) clears `$2000`, `$2001`, the toggle and the pin, and starts the write-ignore window again and puts the beam at (0,0) (the netlist does; no
  other evidence yet). It clears the vblank flag (the netlist does at (0,73); here at once). `t`, `v`, `x` and the memories stay (the wiki's power-up page is unclear about whether the reset signal
  clears `t` and `x`; PLAN.md, Open decisions).
- The background (`render_dot`, called from `tick` for each dot of a visible or the pre-render line):
  when `$2001` bit 3 or 4 is set, tiles are fetched in 8-dot groups on dots 1-256 and 321-336,
  each of the nametable byte, the attribute byte and the two pattern bytes taking 2 dots with the
  read on the second (the wiki's wording), at the addresses `v` gives: `$2000 | v & $0FFF` for the
  tile, `$23C0 | ...` for the attribute (the 2-bit palette picked by coarse X bit 1 and coarse Y bit
  1), and the table of `$2000` bit 4 plus `tile * 16 + fine Y` for a pattern. The pattern and
  attribute shifters (16 bits each, the tile being drawn in the high byte) shift on dots 2-257 and
  322-337 and take the tile fetched in the 8 dots before on dots 9, 17, ..., 249, 329 and 337; the
  pixel of dot `d` (1-256) is bit 15 less fine X, after that dot's shift and reload. `v` steps one
  tile right (`increment_coarse_x`) after each pattern high fetch (dot 8, 16, ...), down one row at
  dot 256 (`increment_y`, with its wrap at row 29 and at 31), takes `t`'s horizontal bits at dot 257,
  and on the pre-render line `t`'s vertical bits on every dot from 280 to 304. A line therefore
  starts with `v` two tiles on, the two prefetched. `frame()` holds, for each pixel drawn at its own
  dot, the NES color number (0-63) with the `$2001` emphasis bits above it (bits 8-6), and the number
  is ANDed with `$30` if bit 0 (greyscale) was set at that dot (`store_pixel`); `copy_rgb(out)`
  turns the frame into `0x00RRGGBB` pixels in a buffer the caller owns. `peek_nametable(address)` is a read of `$2000`-`$2FFF` as `$2007` would see it (mirrored as the board says) with no effect on the address or the read buffer; the blargg runner reads a ROM's on-screen text with it. A pixel is palette entry 0, the backdrop, where the background
  is off (`$2001` bit 3 clear) and in the leftmost 8 pixels unless `$2001` bit 1 shows them. With
  both bits 3 and 4 clear, v does not step or copy, and a pixel is the palette entry v points at
  when its low 14 bits are in `$3F00`-`$3FFF` (the sprite backdrops mirrored), else the backdrop.
  While the picture is drawn (lines 0-239 and 261, rendering on), an access of `$2007` steps v by a
  coarse X and a Y increment together instead of 1 or 32.
- What the PPU leaves out (the picture's output delay, the lags of `$2006` and `$2001` writes, some
  glitches) is listed in `PLAN.md`, Open decisions.

### `Apu` (`src/apu.cpp`)

`CpuBus` owns one (`CpuBus::apu()`) and `run_dots`, once per CPU cycle after the bus access, calls
`Apu::tick`. The `Apu`, `Noise` and `Dmc` take a `Region` (default NTSC): it picks the noise and DMC period tables, the frame counter's steps (`FrameSteps`: `ntsc_steps`, 4-step wrap at 29,830 cycles, or `pal_steps`, at 33,254; 5-step 37,282 or 41,566) and `clock_hz()`, the CPU clock the resampler runs from (`cpu_hz`, or `pal_cpu_hz` = 26.6017125 MHz / 16). The DMC's power-on period is its table's first entry. Not modeled for PAL: the 2A07's DMC DMA halting on an instruction's first cycle (the wiki's APU DMC page). The bus access of a cycle comes before the APU's tick, but a halt flag or length load (register 0 or 3 of a channel) written in the cycle in which the frame counter clocks the lengths must come after that clock, and a load is then ignored if the clock changed the counter (blargg's `pal_apu_tests` 10 and 11): `Apu::write` sees it with `half_frame_next()`, clocks the lengths at once (`clock_lengths(true)`, an early `LengthCounter::clock`, which blocks a load until `end_cycle`) and sets `lengths_clocked_`, which makes the tick's half-frame clock skip them; `Apu::tick` clears it. Nothing of this outlives a cycle, so it is not in the state. The other registers of that cycle are not ordered. Registers: `write(address, value)` takes `$4000`-`$4013`, `$4015` and `$4017`; only
`$4000`-`$4013` and the five channel enables are used. `read_status` is `$4015` (bits 0-3 the length
counters of pulse 1, pulse 2, the triangle and the noise channel, bit 4 the DMC having bytes left,
bit 6 the frame flag, which it clears, and bit 7 the DMC's flag); `peek_status` does not clear.
The frame counter counts CPU cycles since its reset in `frame_cycle_` and acts at the cycles listed
at the top of `apu.cpp`: quarter-frame clocks (the envelopes) and half-frame clocks (the length
counters and sweeps), and in 4-step mode the flag. A `$4017` write sets the mode and inhibit at once
(inhibit also clears the flag) and resets the counter 3 or 4 cycles later by `cycles_`'s parity
(`reset_delay_`); a reset into 5-step mode makes a quarter and a half clock. The flag is `Apu`'s
`irq_asserted`. `$4015` writes call each channel's `set_enabled` (the DMC's also clears its flag). The triangle and noise timers are clocked every CPU
cycle, the pulse timers every other.

`Pulse` is one square channel. `write(reg, value)` takes `$4000`+reg: the duty, halt/loop,
constant-volume and volume bits, the sweep byte, the timer low byte, and the length index with the
timer high bits (which also loads the length counter if enabled, restarts the envelope and sets the
sequencer step to 0). `clock_timer` is called every other CPU cycle; the timer counts `period_`
down and steps the sequencer through the duty table from 7 to 0. `clock_quarter_frame` runs the
envelope (`Envelope`, shared with the noise channel); `clock_half_frame` the length counter
(`LengthCounter`, shared by all channels but the DMC: enable, load by index, clock with halt) and then the sweep (`clock_length` and `clock_sweep` are its two halves), whose target is the period
shifted, added or negated (pulse 1's negate is one more, a one's complement). `output()` is 0 when
the duty bit is low, the length counter is 0, or the channel is muted (period under 8, or target over
`$7FF`), else the constant volume or the envelope's decay, 0-15. 
`Triangle` (`$4008`-`$400B`): `clock_timer` counts `period_` down once per CPU cycle and, at 0, steps
the 32-entry waveform (`triangle_level`: 15 down to 0, then 0 up to 15) only if the length counter
and the linear counter are nonzero, so a stopped channel holds its level. `clock_quarter_frame` is
the linear counter (reload if the flag is set, else count down; the flag clears if control is clear),
`clock_half_frame` the length counter, whose halt flag is the control bit. A `$400B` write sets the
reload flag.

`Noise` (`$400C`-`$400F`): `clock_timer` shifts the 15-bit register every `ntsc_noise_periods[index]` (`pal_noise_periods` on PAL) CPU
cycles, feedback bit 0 xor bit 1 (bit 6 in short mode) into bit 14. `output()` is 0 if bit 0 is set
or the length counter is 0, else the constant volume or the envelope.

`Dmc` (`$4010`-`$4013`): the memory reader (`address_`, `bytes_remaining_`, a one-byte buffer) and the
output unit (a timer of `period_` CPU cycles from `ntsc_dmc_periods` or `pal_dmc_periods`, an 8-bit shift register, a 7-bit
`level_`). `clock_output` steps the level by 2 up or down with the register's low bit (not while
`silent_`, and not past 127 or below 0), shifts, and after 8 bits takes the buffer, if it is full,
into the register, and then asks for a reload fetch if bytes remain. `set_enabled(true)` restarts
the sample only if no bytes remain and, 3 cycles later, asks for a load if the buffer is empty;
`false` ends the sample and cancels the request. The Dmc does not read memory: it says what it
wants (`dma_request`: none, load or reload), where from (`fetch_address`), and takes the byte in
`supply`, which steps the address (`$FFFF` to `$8000`), counts down, and at the end restarts (loop)
or sets the interrupt flag (if enabled). The flag is an IRQ source with the frame counter's, and
the output unit runs on whatever the buffer holds. `output()` is the level, 0-127.

Sound: `Apu::mix(pulse_1, pulse_2, triangle, noise, dmc)` is the wiki's nonlinear formula,
`95.88 / (8128 / (p1 + p2) + 100)` plus `159.79 / (1 / (t / 8227 + n / 12241 + d / 22638) + 100)`,
each group 0 when its inputs are all 0, read from tables (`MixTables` in `apu.cpp`, built at compile
time): the pulse group by the sum of the two levels, and the terms `t / 8227`, `n / 12241` and
`d / 22638` by each level, added in the formula's order so the result is the formula's bits. (The
wiki's 203-entry table for the second group is a linear approximation and is not used.) The tables
are indexed by the channels' levels, so the state loader bounds the four fields that reach
`output()` (`Pulse::volume_`, `Noise::volume_`, `Envelope::decay_` below 16, `Dmc::level_` below
128). `mix()` takes the channels' `output()`s, so it is 0.0 to 1.0. The triangle sits at its last level when stopped, so a console at power-on mixes 0.2464, which
the high-pass takes out. `set_sample_rate(hz)` turns sampling on (0 off); then each `tick` adds the
cycle's `mix()` to the `Resampler`, a box filter: a sample is the mean of the `cpu_hz / hz` cycles
it spans, a cycle on the boundary split in proportion. `take_samples()` returns the samples made
since the last call, each through the `OutputFilter`: a one-pole high-pass at 90 Hz and low-pass at
14 kHz, run at the sample rate. Nothing plays them yet (step 7.5); a caller gets the `Apu` from
`console.bus().apu()`.

### `Console` (`src/console.cpp`)

The machine so far: it owns the cartridge (a `Mapper` it is given), the `Ppu`, the `CpuBus` that
refers to both, a private `CycleBus`, and the `Cpu<CycleBus>`, declared in that order so that they are
built in that order. It cannot be copied. The constructor schedules the CPU's reset, as power-on is
one, so a new console starts at the reset vector. It is built with a `Region` (default `ntsc`), which it hands to the `Ppu`
and, through `CpuBus`, to the `Apu`; `region()` returns it. The `Ppu`'s frame timing, the dots per cycle and the `Apu`'s tables and clock follow it; the palette and the frontends do not yet (PLAN, step 10). `CycleBus` is the bus the CPU sees: it forwards each
access to the `CpuBus` and then runs `run_dots`, the cycle's PPU dots (NTSC: three, the master clock
divided by 12 for the CPU and by 4 for the PPU; PAL: 3.2, divided by 16 and by 5, kept as `dot_fifths_per_cycle_` (15 or 16)
and `dot_fifths_left_`, so five cycles run 3, 3, 3, 3 and 4 dots, the fourth on the fifth cycle from power-on: the wiki gives the
ratio and not which cycle, so that is a choice), handing the CPU the PPU's NMI pin after each dot.
`tick` is the CPU's tick plus the DMA bookkeeping below; `ppu_dots` is the PPU's own count. `run_frame` ticks until the
beam goes from line 239 to 240, which leaves a complete picture in the PPU's `frame()`. `step_instruction` ticks until
the CPU reports the end of an instruction, an interrupt entry or the reset, and returns that result.
`reset` schedules the CPU's reset and resets the PPU's registers; the clock goes on, as the reset
button does not stop the PPU.

IRQ: a device that can raise the CPU's IRQ implements `IrqSource::irq_asserted` (a level, held until
the program acknowledges the device) and is registered with `Console::add_irq_source`; the cartridge
is, always (`Mapper` is an `IrqSource`, false unless it overrides), and so is the `Apu` (its frame interrupt). `run_dots`, after the dots, gives the CPU's IRQ line the OR of all sources as it stood at the
end of the previous cycle (`irq_before_`), so the CPU polls an IRQ one cycle after a source raises it
(NMI has no such delay). blargg's `cpu_interrupts_v2` 3, 4 and 5 need it.

DMC DMA: when the `Apu`'s `Dmc` has a request, `start_dmc_dma` (at the end of `tick`) starts it: a
load halts on a get cycle, a reload on a put one (get is an even `m6502_cycle_info_t::cycle`; the
number of the last cycle is kept in `cycle_`, and `next_is_get` says which half comes next), so the start waits for a cycle of the right half
and RDY drops for the next. Then `CycleBus::read` runs `held_cycle` for each held read: the halt
cycle, a dummy cycle, an alignment cycle if the next is not a get cycle, and the get, a read of
`Dmc::fetch_address` through `CpuBus` whose byte goes to `Dmc::supply`. That is 3 cycles, or 4
for a reload that was not delayed: a halt that lands on a write cycle does not happen until the
next read, which is on the other half. In the halt, dummy and alignment cycles the halted CPU
repeats its read through `CpuBus`, with the side effects of a register read (the `$2007` address
steps); a controller port is read only on the first of them, as it clocks once for a set of reads.
With an OAM DMA running (or starting on the same cycle: `CycleBus::write` turns a DMC halt that
sits on the `$4014` write into the same state) the DMC DMA is `DmcDma::with_oam`: its halt, dummy and
alignment cycles are cycles of the OAM DMA, which goes on through them, and the get takes a get
cycle from it, so a fetch costs the OAM DMA 2 cycles. If the OAM DMA ends inside those first cycles
the DMC DMA goes on alone as a halt, which makes it cost 1 or 3 at the very end (the wiki's last two
OAM cycles).

OAM DMA: `CycleBus::write` notes a write to `$4014` (`CpuBus` itself ignores it) with the page.
`tick`, once the write's cycle is over, lowers RDY (at the start of the next `tick`, from the state),
so its next cycles are held reads; `CycleBus::read` then does not read but runs `dma_cycle` and the
dots, and returns the bus's value (the CPU's repeated read is lost). The held cycles are 513, plus 1 if the write cycle's number is
odd: the halt, the alignment cycle if any, then 256 pairs of a read of `page * 256 + i` through
`CpuBus` and a write of it to `$2004`, so OAMADDR starts where it was and wraps. When the last write
is done the next `tick` raises RDY, and the CPU makes the read it was held on. Which parity pays for
the alignment is a choice (PLAN open decisions).
The order inside a cycle is the choice the blargg `ppu_vbl_nmi` tests allow, kept in `run_dots`: a
read or write sees the PPU as of the dots before it, and the CPU's interrupt poll, which comes at the
end of the cycle, sees the pin as the cycle's own dots left it. With the poll before the dots, tests 05
and 07 are off by 3 dots. Where in the cycle the CPU really samples the PPU is not documented (see
`PLAN.md`).
After each dot the pin goes to the CPU's NMI line only if it differs from `nmi_pin_`, the level last
given, since the CPU keeps the level and a repeat does nothing; a load sets `nmi_pin_` to the opposite
of the pin so that the first dot after it gives the line again.

### Save states (`state.h`, `Console::save_state` and `load_state`)

`StateIo` is one reader or writer over a byte vector. Every component has one `state(StateIo&)` that
names its fields in order, so the same code saves and loads and the two cannot disagree: `value`
(integers little-endian at their own width, `bool` as a byte, `std::array` element by element),
`bounded(v, limit)` for an index or count that must be below `limit` when loaded, `choice(e, last)`
for an enumeration, and `require(condition)` for a rule that ties fields together. A reader that
runs out of bytes or reads a value those refuse fails and stays failed; `done()` also wants every
byte used. The fields that index arrays are bounded (the PPU's line, dot, `v`, sprite evaluation
counters; the pulse duty and step, the triangle step; the discrete boards' bank), so a state edited
by hand with its CRC repaired cannot make the emulator read outside an array.

`Console::state` goes: the CPU's `m6502_snapshot_t` a field at a time (restored with
`Cpu::restore`, which fails for a state the CPU cannot be in), `Ppu::state`, `CpuBus::state` (RAM,
the two `Controller`s' shift register and strobe, `Apu::state`, the data bus), the console's own DMA
and IRQ-pipeline fields, and `Mapper::state`, which every board starts with `state_cartridge` (the
mapper number, the sizes and CRC-32s of PRG and CHR, so a state of another game or board is
refused) and then its registers, PRG RAM and CHR RAM. The ROMs are never in a state. Not in it
either: the buttons the host holds (the host sets them again), the IRQ sources a test adds, and the
sound being made: after a load `Apu::state` starts the resampler and filters over at the rate they
had, so the samples waiting are gone and the sound has a seam there.

`save_state` frames the payload with the magic `QNST`, the format version (5), the payload's length
and its CRC-32 (`frame_state`, a hand-written bit loop, as the standard library has none and the
project has no zlib). `load_state` checks the frame first (`unframe_state`: a cut, lengthened,
altered or other-version file is refused before anything is touched; the payload then starts with the console's `Region`, which a console of the other region refuses), then saves the console's own
state, reads the new one straight into the console, and if that fails part-way (a state of another
cartridge fails at the board, the last thing read) reads the saved one back, so a refused load leaves
the console as it was. About 146 KB, a few milliseconds each way (the picture, `frame_`, is most
of it). Only for the same build: the CPU's snapshot is the CPU library's own and "in the same
library version" by its header, and nothing here converts old states.

### Debugger hooks (`observer.h`, `debugger.h`)

`Console::set_observer` attaches one `Observer` (not owned; null detaches). The console tells it
two things, both with a null test as the only cost when nobody listens (about 2% of a frame in
Release). `access` is called for every access that reaches the bus, in the order they happen: the
CPU's reads and writes (`Master::cpu`, with the `Access` kind the CPU reported, so dummy reads and
the dummy write of a read-modify-write are there), the OAM DMA's reads of the page and writes to
`$2004` (`Master::oam_dma`), and the DMC's fetch (`Master::dmc_dma`). The CPU's read in a cycle the
OAM DMA holds goes nowhere and is not reported; the repeated reads of a DMC halt do reach the bus
and are. They go through `Console::bus_read` and `bus_write`, which also `CycleBus` uses.
`cycle` is called at the end of each `Console::tick`, after the dots and the APU's tick, with the
CPU's `Tick` (held or not, and whether it ended an instruction) and the PPU's scanline and dot.
`peek` is not an access, and no observer is part of a save state.

`Debugger` is the ready-made observer for a frontend. A breakpoint is an address: the console is
stopped when the CPU is between instructions (`Tick::result` says an instruction, an interrupt
entry or the reset ended) with `pc` at it, so the instruction has not run and `set_registers` is
allowed; a breakpoint on the reset vector stops after the 7 cycles of the reset, and one on a
handler as the interrupt is entered. A watchpoint is a range and a read, write or either, and
stops the console at the end of the cycle of the access, which may be in the middle of an
instruction; it sees every access above whatever its kind or master, and `StopInfo::access` says
which it was, for the frontend to filter. Stopping is `Console::request_stop`: `run_frame` returns
early after the cycle and runs nothing while the request stands, `Debugger::resume` clears it, and
`tick` and `step_instruction` do not look at it. `stop()` keeps the first thing that stopped the
console until `resume`. `set_trace` takes a function called at the end of every cycle. Only
`Debugger` itself knows breakpoints and watchpoints; the console knows only the observer and the
stop request. The window uses it through its debugger pane (below).

`frontend/debug_view.h` is the text for a pane, without wxWidgets. `cpu_snapshot(console)` gives a
`CpuSnapshot` (PC, A, X, Y, SP, P as the library keeps it with bit 5 set and B clear, `cpu_cycles()`, and
the beam's scanline and dot), and `cpu_flags` names the six flags the pane shows (N V D I Z C, with their
bits). `disassemble(bus, from, count)` lists instructions with their address and length through the
library's `m6502_disassemble`, which needs a CPU with a `peek` callback: it makes a CPU of its own over
`CpuBus::peek` that never ticks, so the console is untouched and no register read has a side effect;
an address past `$FFFF` wraps. Disassembling goes forward only (a listing before PC is ambiguous on a
6502). `between_instructions(console)` says whether the CPU is at an instruction start (the library allows
setting registers only there, so it sets them to what they are), because a listing from PC means
something only then.

The window: `DebugPane` (`frontend/debug_pane.h`) is a separate, resizable `wxFrame`, top to bottom: a
bold status line; Pause or Continue (one button, named for what it will do), Step and Step frame,
with F8, F10 and F11 as keys; a CPU box (`make_cpu_box`, `show_cpu`) with the
registers as cells, a small label over a bold value, the six flags as letters (bold when set, dim when clear,
the flag's name in a tooltip) with P in hex beside them, and the cycle, scanline and dot under them. A
value that differs from the state before the last change of time (`before_`, moved on only when the cycle
count has moved, so a refresh at the same stop keeps the marks) is amber, so a Step shows what it changed;
the first look at a game, and a reset, mark nothing. Then four tabs. *Code* is a `wxListCtrl` of
the listing from PC: `▶` and bold at PC, `●` and red at a breakpoint, and a double-click on a line
toggles a breakpoint there. *Memory* is a hex dump (`MemoryList`, an owner-drawn `wxVListBox`, so a row is drawn only
when seen) over a choice of CPU memory ($0000-$FFFF through `CpuBus::peek`), the nametables ($2000-$2FFF
through `Ppu::peek_nametable`) or sprite memory (`Ppu::oam`), with a Go to field (an address, Return; the
row becomes the first shown) and PC, which selects the row at the program counter. The list keeps a copy
of the memory it shows (`now_`) and one from before the cycle count last moved (`before_`), taken through
the `peek` function the frame puts in `DebugState` (`Frame::debug_peek`, which reads nothing once the
console has gone), so scrolling never calls `peek`; a byte that differs between them is drawn amber, in the
hex and in the characters (`hex_row_layout` says where each is in a `format_hex_row` line). While the game
runs `Frame::update_status` calls `DebugPane::refresh_memory` every 200 ms (`memory_refresh_milliseconds`),
which refreshes this tab alone and only while it is the one showing, marking what changed since the last
refresh; at a stop the marks are what the Step or Step frame changed, and stay however often the pane is
refreshed there. A Release build at 60 fps showed 59.8 with the tab live, and no sound gaps. The list is also a small hex editor: a click puts an outline
on a byte (the row is computed from the click, since `HitTest` gave the wrong row; the base class's row selection is left to Go to
and PC), two hex digits set it (the first shows as `A_`, the second sets the byte and moves on), the arrows move the outline and Esc
drops a first digit. Only what has no effect beyond its value can be set (`memory_editable`): the internal RAM
`$0000-$1FFF` (`CpuBus::poke`, which leaves the data bus alone and refuses any other address), the nametables
(`Ppu::poke_nametable`, by the board's arrangement) and sprite memory (`Ppu::poke_oam`, stored as given); the rest of CPU memory
(registers, the cartridge) has effects a poke would hide, so its outline is dotted and typing does nothing. The pane's `Actions::poke`
(set by the `Frame`, which calls the core) does it and the list reloads, so the byte shows as changed; it works while the game
runs. *Breakpoints* is one form (a choice of Execute, Write, Read or Read or
write; an address, or a range for the watch kinds; Add, or Return in the field) over one list of
breakpoints and watchpoints, with Remove selected (also Delete) and Remove all. *Graphics* draws the two
pattern tables (`PixelView`, 128 by 128 pixels shown at 2x with no smoothing) in the palette a choice
names (background or sprite, 0-3), above the 32 palette entries (`PaletteView`: swatches with their color
numbers, the background's row over the sprites'). `pattern_table_image(peek_pattern, table, colors)`
makes the pixels: a tile is 16 bytes, the low plane in the first 8 and the high in the next 8, the
leftmost pixel in bit 7, 16 tiles a row; `palette_colors(peek_palette, which)` gives the 4 colors, entry 0 the
universal backdrop. Both read through `GraphicsPeek` in `DebugState` (`Frame::debug_graphics`, from
`Ppu::peek_pattern` and `Ppu::peek_palette`, which tell the board nothing, unlike the PPU's own bus whose
addresses the MMC3's A12 filter watches). `refresh_graphics` redraws every 200 ms while the tab shows, as
the Memory tab does. A "Show" choice switches to the *Nametables* view: `nametables_image` makes the
512 by 480 picture of the four tables ($2000 top left, $2400 top right, $2800 and $2C00 below, as
`Ppu::peek_nametable` has them, so tables the board shares look alike): a tile byte names the pattern in
the table `$2000` bit 4 picks and the attribute byte at `$23C0 + (row / 4) * 8 + column / 4` gives
the palette of each 2 by 2 tiles. `scroll_position(t, fine_x)` is the top left of the window the PPU shows,
from `yyy NN YYYYY XXXXX`; it uses t, the temporary address, which holds what the game last wrote with
`$2000` and `$2005`, so a split screen shows its last setting, not the mid-frame one. The `PixelView` marks it as
a red rectangle that wraps at the picture's edges, draws dotted lines between the tables, and reports the pixel under the
pointer, which `nametable_tile_text` turns into a line (table address of the tile and of its attribute byte,
the byte, the palette). `Console::mirroring()` gives the arrangement for the line above the picture;
`PpuState` carries `$2000`, t, the fine X and the mirroring in `GraphicsPeek`. The page is a
`wxScrolledWindow`, since the picture is as tall as the window. The third choice, *Sprites*, shows
OAM (`Ppu::oam()` through `GraphicsPeek::oam`): `sprite_sheet_image` draws the 64 sprites as 8 columns by 8
rows of cells, each 8 wide and 8 or 16 tall (`$2000` bit 5), in the sprite palette of its attribute with its
flips and the pattern table the PPU would use (bit 3 for 8 by 8; the tile's bit 0 for 8 by 16, where the
sprite is the even tile over the next, as `Ppu::fetch_sprite` does); transparent pixels are dark grey and
sprites with a Y of `$EF` or more, which never show, are dimmed. `sprite_text` names one (OAM address,
position, tile, palette, behind, flips); pointing at a cell shows it and outlines the cell. The picture
resizes with the sprite height, so `PixelView::set` takes its height from the pixels.

*Labels.* `SymbolTable::load_mlb` reads a Mesen label file: one `Type:Address[-Address]:Name[:Comment]`
per line, of which the types R (internal RAM) and G (a CPU address) are kept; P, S and W lines are offsets
whose CPU address depends on the mapper or the board, so they are counted in `SymbolsLoaded::skipped`
and left out (the reasons and sources are in PLAN.md 9.7.5). `name_of(address)` gives the label, or
`name+N` inside a labelled range; `label_at` only a label that starts there; `find(name)` the address.
`name_addresses` puts the names into an instruction's text from the library's disassembler (a `$` and 2 or 4
hex digits, not after `#`), and `parse_address` and `parse_range` take an optional table so a field accepts a
label (which wins over hex of the same spelling; `$ABC` is hex). The `Frame` keeps one `SymbolTable`
(`symbols_`), clears it when a game loads, loads `<ROM>.mlb` beside the ROM quietly, and loads more through
`DebugPane::Actions::load_labels` (the pane's "Labels..." button); it gives the pane a pointer in
`DebugState::symbols`, which the Code tab (a Label column and named operands), the Breakpoints list and the
address fields use. *Trace* has the
Record trace box, a count, and the trace. The pane keeps no emulation state: `show_state` takes a
`DebugState` (what to show, made by `Frame::refresh_debugger`), and its `Actions` are
`std::function`s the `Frame` sets. Closing only hides it. The `Frame` (Machine > Debugger) makes it on first use and keeps
`breakpoints_` itself, so they outlast a ROM and a closed window; a `qnes::Debugger` is attached to the
console only while the pane shows (`attach_debugger`, `detach_debugger`), and `open` and `close_rom`
detach it before the console goes. `run` stops the frame loop when `debugger_->stop()` has a reason,
pauses (`set_paused(true)`) and says why; `set_paused(false)` calls `Debugger::resume`, so Continue,
Pause and a menu resume all let go of a stop. Step and Step frame (`debug_step`) pause, resume the
debugger, run one `step_instruction` or `run_frame`, drop the audio made, redraw and refresh; a
jammed CPU is refused (a step would never reach a boundary). The pane is refreshed at each of
those and not while the game runs. Watchpoints: the form's range is parsed by `parse_range` (Execute
takes one address only); the `Frame` keeps `watchpoints_` like `breakpoints_`. They stop on every access that reaches the bus, as `Debugger` documents (opcode fetches and dummy
reads count; the window does not filter), at the end of that cycle, and the status gives the value and
address.

The trace: `TraceLog` (`debug_view.h`) is a ring of 2000 small records (registers, beam position, the
instruction's three bytes read with `peek`, the cycle count), made by `record` from the
`Debugger::set_trace` hook at each cycle that ended an instruction, an interrupt entry or the reset
(where PC is the next instruction); `line(i)` formats one on request, oldest first, in the nestest
log's form, disassembling from the stored bytes (the library's `m6502_get_trace` needs the raw CPU,
which `Cpu` keeps private). It is lazy because formatting every line as it was made slowed the
window to about 45 frames a second. The pane's "Record trace" box turns it on (`Frame::tracing_`,
`install_trace`; ticking it clears the buffer, and a new ROM clears it); the Trace tab shows it,
newest last, and Save... writes `TraceLog::text()` (the kept lines, oldest first) to a file the user picks
(`DebugPane::save_trace`; the suggested name has no extension because the macOS panel doubles one). The buffer lives in the `Frame`, and recording happens only while the pane shows, as
the `Debugger` does. Not done: writing as it runs (only what the buffer kept is saved), a cycle-level trace, setting registers.

## Mappers

### `Mapper`

The cartridge board as the console sees it: `cpu_read` and `cpu_write` on the CPU side (`$4020` to
`$FFFF`), `ppu_read` and `ppu_write` on the PPU side (the pattern tables, `$0000` to `$1FFF`), and
`mirroring`, the nametable arrangement right now. `cpu_read` returns a `std::optional`: empty means
the board puts nothing on the bus at that address, so the console can supply the open-bus value
itself. Mappers are not copyable. `cpu_cycle` (once per CPU cycle, default nothing) is for boards
that count cycles. `ppu_address(address, dot)` is every address the PPU puts on its bus, for boards
that watch A12 (`Mmc3`). `irq_asserted` is the board's IRQ level (`Mapper` is an `IrqSource`, and
`Console` adds it as one). `save_ram` and `load_ram` are the battery-backed RAM as bytes: by default there
is none (empty, and `load_ram` refuses); `Mmc1` and `Mmc3` have their 8 KB of PRG RAM when the header's battery
flag is set, and `load_ram` refuses any other size and changes nothing. `Console::save_ram` and
`load_ram` pass them on. The core touches no file: the caller keeps the bytes between runs.

### `Board` and `BoardOf` (`board.h`)

Every board derives from `Board`, which does what boards have in common so that a board is only its
registers. It owns the image (`cart_`), 8 KB of CHR RAM and of PRG RAM, `mirroring_` (the header's
until the board says otherwise) and two tables of pointers: `prg_page_`, the 8 KB of PRG ROM at each
quarter of `$8000`-`$FFFF`, and `chr_page_`, the 1 KB of CHR at each eighth of the pattern space,
with a flag for whether it is RAM. `cpu_read`, `cpu_write`, `ppu_read` and `ppu_write` are one
table lookup; `$6000`-`$7FFF` is the PRG RAM if the board called `use_prg_ram(battery, size)` (8 KB
by default, any multiple of 8 KB) and `prg_ram_on_` is set (`prg_ram_protect_` stops writes), the
8 KB bank that `map_prg_ram(bank)` last chose (a number past the RAM wraps; a state holds the RAM
with `state_prg_ram`, and the board's `update_banks` restores the bank), and everything else below
`$8000` is open bus. A write to `$8000` or up goes to the board's `write_register`; one below it goes to the RAM, if it is on, and then to `write_low_register` (a no-op unless a board overrides it: mappers 79 and 140).

A board points the tables with `map_prg(address, size, bank)` and `map_chr(address, size, bank)`
(`map_chr_ram` for the RAM on a board that has ROM too): the window at `address` of `size` bytes
shows bank number `bank` of that size, and a number past the end of the ROM wraps. The wrap and
every index into the ROM are in `board.cpp`, once; a board cannot index past its ROM. A ROM smaller
than a window repeats in it, which is how a 16 KB NROM fills `$8000`-`$FFFF`. A board's
`update_banks` reads its registers and calls those for every window (and sets `mirroring_`); it
runs when the board is made, after each register write that changes a mapping, and after a state
load, which is why state holds only the registers and never the tables. `Board::state` writes
`state_cartridge`, the board's `board_state` and then `update_banks`.

`BoardOf<Derived>::create` is how a board is made: null unless `Board::fits` (PRG a multiple of
8 KB, CHR RAM or a multiple of 1 KB of CHR ROM) and the board's `accepts` hold, then the private
constructor (the class makes `BoardOf<Derived>` a friend), then `update_banks`. Tests and the
table call `Derived::create`.

**To add a board:**
1. In a header, `class Foo final : public BoardOf<Foo>` with `friend class BoardOf<Foo>;` and the
   private members `static bool accepts(const Cartridge&)`, a constructor `explicit Foo(Cartridge
   cart) : BoardOf(std::move(cart)) {}` (add `use_prg_ram(true)` for battery RAM), `update_banks`,
   `write_register` and `board_state`, and the registers as data members. Put the wiki page and the
   choices it leaves open in the class comment.
2. In a source, `accepts` (the mapper number and the sizes the board ever had), `update_banks`
   (`map_prg`, `map_chr`, `mirroring_`), `write_register` (decode the address, store the value, call
   `update_banks`) and `board_state` (`io.value` of each register and RAM, in a fixed order). Override
   `cpu_cycle`, `ppu_address` or `irq_asserted` if the board counts cycles, watches A12 or has an IRQ,
   and `write_low_register` if it has registers below `$8000`. Add the source to `CMakeLists.txt` if it is new.
3. One line in the table in `mapper.cpp` (number, name, `make<Foo>`).
4. A test file for the registers. The sweep in `test_mapper.cpp` already covers every board in the
   table: it makes each over a range of exact sizes and drives random register writes and accesses,
   which the sanitizer build turns into a failure if an index leaves its array.

### `Nrom`

`accepts` wants mapper 0, a PRG of 16 or 32 KB and an 8 KB CHR (ROM, or RAM if the image has none).
`update_banks` maps the PRG as one 32 KB window at bank 0, which repeats a 16 KB ROM in the upper
half, so the vectors at `$FFFA` are the end of the one bank, and the CHR as one 8 KB window. There
are no registers and no PRG RAM, as on the real board: everything below `$8000` is open bus (the
blargg runner gives its ROMs the RAM they report through; see `qnes_blargg`). CHR ROM ignores
writes; with no CHR ROM the board has 8 KB of RAM, zero at start. Mirroring is whatever the header said.

### MMC3 (`mmc3.h`)

`write_register` decodes only address bits 14-13 (which of the four pairs) and bit 0 (even or odd):
`$8000` sets `select_` (register number, PRG mode bit 6, CHR inversion bit 7) and `$8001` loads
`bank_[select_ & 7]`, each followed by `update_banks`; `$A000` sets `mirroring_` unless the header is
four-screen; `$A001` the PRG RAM's enable and write-protect bits (`prg_ram_on_` and
`prg_ram_protect_`: a disabled RAM reads as open bus and ignores writes); `$C000`-`$E001` are the IRQ
latch, reload, disable and enable. `update_banks` maps the four 8 KB PRG windows (the last two banks
fixed, R6 swapping with the second-last by the PRG mode) and the eight 1 KB CHR windows, with
`chr_bank` swapping the halves when inverted and taking R0 and R1 as 2 KB banks (low bit left out)
and R2-R5 as 1 KB ones. Numbers wrap in `map_prg` and `map_chr`. The reasons for the unstated choices
are in the class comment.

Mappers 74 and 191 are the same class: `accepts` takes the three numbers, and `chr_ram_page` says
whether a 1 KB bank number is a page of the board's 2 KB of CHR RAM (banks 8 and 9 on 74, any number
with bit 7 set on 191, whose low bit picks the page); `update_banks` then uses `map_chr_ram` for
that window and `map_chr` for the others. The RAM is the same 8 KB array mapper 4 uses for a CHR RAM
board, so the state already holds it. A 191 image must have exactly 128 KB of CHR ROM: the 256 KB
board has an outer register that is not modeled. Both need CHR ROM.

The counter: `ppu_address` sees A12 of each address. On a rise it clocks (`clock_counter`) if A12 was
low at least `a12_low_dots` (9, three CPU cycles) since it was first seen low; the dots come from
the PPU. With background at `$0000` and sprites at `$1000` that is one clock a line at about dot
260, in the sprite fetches; the nametable fetches between them are too short to count. A clock
reloads the latch if the counter is 0 or `reload_` is set, else decrements, and `irq_` is set if the
result is 0 and IRQs are enabled; `$E000` clears it and disables, `$E001` enables, `$C001` sets
`reload_` and ORs the counter with `$80`. That is the "new" behavior. A NES 2.0 image with submapper
4 (`old_irq()`) is the "old" one: `irq_` is set only if the counter was not 0 before this clock (the
`$C001` OR is what makes it not 0, so a latch of 0 gives the one IRQ of the forced reload). `irq_` is
the board's `irq_asserted`, which `Console` ORs into the CPU's IRQ line after each cycle.

### MMC1 (`mmc1.h`)

Four 5-bit registers (control, CHR 0, CHR 1, PRG) are loaded serially. `cpu_write` to `$8000` and up
with bit 7 set (`write_register`) clears `shift_` to `empty_shift` (`$10`) and ORs `$0C` into `control_`; otherwise
`load_register` shifts bit 0 in at the top. The `1` of `empty_shift` reaches bit 0 after four
shifts, which is how the fifth write knows it is the fifth: it then stores `shift_` in the register
that address bits 14-13 name and empties it, and `update_banks` turns the registers and the control's
PRG and CHR modes into the PRG windows (16 or 32 KB), the CHR windows (4 or 8 KB) and `mirroring_`.
Bank numbers wrap in the base class; a 512 KB ROM uses CHR bank 0's bit 4 for its outer half. Power-on
is `control_ = $0C`. The reasons are in the class comment.

The PRG RAM is 8 KB at `$6000`, on, whatever the PRG register's bit 4 says, unless a NES 2.0 header
gives its size (`Cartridge::prg_ram_size` plus `prg_nvram_size`; the constructor makes the RAM that
big if it is 16 or 32 KB, else 8 KB, and `header_ram` is the sum). On a board with CHR RAM
`update_banks` then also does the RAM: exactly 8 KB and a ROM of 256 KB or less is SNROM, and CHR bank
0's bit 4 sets `prg_ram_on_` off (open bus, writes lost); 16 KB is SOROM, bit 3 of CHR bank 0 the 8 KB
bank; 32 KB is SXROM, bits 3 and 2. CHR bank 0 is used in 4 KB CHR mode too. A board with CHR ROM
(SZROM) and an iNES image, which has no sizes, keep the plain 8 KB; the whole RAM is saved when the
header has the battery flag.

The chip drops a write that comes on the cycle right after another write (a read-modify-write
instruction makes such a pair), unless it is the bit-7 reset. For that `Mapper::cpu_cycle()`, which
`Console::run_dots` calls once per CPU cycle after the access (every cycle, DMA's too), lets `Mmc1`
count cycles; `last_write_` is the count at the last write plus one, so a write is consecutive when
it equals the count now. Only writes the board sees count, not the CPU's other writes, so a first
write elsewhere does not make the next one ignored.

### The latch boards (`discrete.h`)

`make_mapper(cart)` finds `cart.mapper` in the table in `mapper.cpp`, the one list of boards (it also
gives the names and the numbers the window and `qnes_dump` show), and calls that board's `create`
(`BoardOf::create`), which returns null for sizes the board never had; `qnes_dump` and the window use
it, so they run any of these. A new board is a line in that table. Each board has one register, written by any write to `$8000`-`$FFFF`, no PRG
RAM (reads below `$8000` are open bus) and, unless a NES 2.0 header gives mapper 2, 3 or 7
submapper 2, no bus conflicts (the class comment says why; with submapper 2 `write_register` first
takes the AND of the value and the ROM byte at the address, `Board::with_bus_conflict`). A bank
number past the ROM wraps with `%`, and every board starts on bank 0; neither is given on the wiki.
- `Uxrom`: `bank_` (16 KB) shows at `$8000`-`$BFFF`; `$C000`-`$FFFF` is always the last bank. CHR is
  8 KB of RAM, or of ROM if the image has exactly 8 KB.
- `Cnrom`: PRG is read as NROM's is (16 KB repeats). `bank_` (8 KB) picks the CHR ROM at `$0000`;
  CHR writes are ignored. `create` refuses a CHR ROM that is not a whole number of 8 KB banks.
- `Axrom`: bits 0-2 pick a 32 KB bank over all of `$8000`-`$FFFF`; bit 4 makes `mirroring()` return
  `single_high` instead of `single_low`, and the PPU follows it at once. CHR is 8 KB of RAM.
- `Gxrom` (mapper 66, GNROM and MHROM): the register is `xxPP xxCC`, bits 4-5 a 32 KB PRG bank and
  bits 0-1 an 8 KB CHR ROM bank (other bits unused); the header sets the mirroring and nothing
  changes it. No PRG RAM and no CHR RAM, so an image with CHR RAM is refused. The wrap by `%` is
  what makes an MHROM's two PRG banks take all four values of `PP`. The wiki says the board has bus
  conflicts but not of which kind, so none are modeled, as above.
- `Sa008a` (mapper 148, Sachen SA-008-A and Tengen 800008): the register is `.... PCCC` at
  `$8000`-`$FFFF`, bit 3 a 32 KB PRG bank and bits 0-2 an 8 KB CHR ROM bank (mapper 79's bits, which
  has them at `$4100`-`$5FFF`). Unlike the others its wiki page says it has bus conflicts, so every write
  is ANDed with the ROM byte it meets (`with_bus_conflict`) whatever the header says. The page gives
  the SA-008-A's decode as the mask `$E000` and the rest's as `$8000`; the whole range is taken. It
  says nothing of mirroring (the header sets it) or PRG RAM (none), and a CHR RAM image is refused.
- `ColorDreams` (mapper 11): the register is `CCCC LLPP` at `$8000`-`$FFFF`, bits 0-1 a 32 KB PRG bank
  and bits 4-7 an 8 KB CHR ROM bank; bits 2-3 (the lockout defeat) do nothing. Bus conflicts only on
  NES 2.0 submapper 2 (the page: all commercial games; submapper 0 unknown, and some prototypes break
  with them). The header sets the mirroring.
- `Bnrom` (mapper 34, the I-IM/BNROM board): bits 0-1 pick a 32 KB bank; CHR is 8 KB, RAM or ROM.
  Conflicts on submapper 2 only, though the page says the board has them (the rule of the other boards
  without a "board's own" statement, as above). NINA-001 (submapper 1, or CHR ROM over 8 KB), whose
  registers at `$7FFD`-`$7FFF` sit over PRG RAM, is refused.
- `Camerica` (mapper 71): `$C000`-`$FFFF` is `.... PPPP`, the 16 KB bank at `$8000` (the low 4 bits,
  wrapped; the chips differ in width), with the last bank fixed at `$C000`; CHR is 8 KB. On NES 2.0
  submapper 1 (Fire Hawk) `$8000`-`$9FFF` is `...M ....`, which of the two nametables all four
  addresses show (0 is the first; the page does not say), the header's mirroring holding until it is
  written. Without the submapper writes there do nothing. No bus conflicts.
- `Nina006` (mapper 79): `.... PCCC` like mapper 148 but at `$4100`-`$5FFF` through
  `write_low_register`, where the wiki's address pattern is `(address & $E100) == $4100`; the write
  also reaches no ROM, so there are no conflicts. FCEUX's extra CNROM switch at `$8000` (for games
  GoodNES mislabeled, per the page) is not there.
- `Jf11` (mapper 140): `..PP CCCC` at `$6000`-`$7FFF` (`write_low_register`): bits 4-5 the 32 KB PRG
  bank, bits 0-3 the 8 KB CHR bank. No PRG RAM, as the register is there.
- `Uxrom180` (mapper 180, Crazy Climber): UxROM turned around: `$8000` is the first 16 KB, fixed, and
  `.... .PPP` at `$8000`-`$FFFF` picks the 16 KB at `$C000`. The page lists bus conflicts as the
  board's (the game relies on its AND gate), so they apply whatever the header says.

## The nestest runner (`tests/nestest.cpp`)

An executable, `qnes_nestest ROM LOG`, built only when `QNES_NESTEST_ROM` and `QNES_NESTEST_LOG` are
given to CMake, and registered with CTest then. It loads the ROM through `parse_ines` and `Nrom`,
builds a `Console`, runs the reset sequence (7 cycles, which is where the log starts counting), then
uses `set_registers` to put the CPU in the log's first state: PC `$C000`, SP `$FD`, P `$24`, A, X and
Y zero. For each line of the log it parses the PC, A, X, Y, P, SP, `CYC` and the PPU's scanline and
dot, compares them with the CPU's registers, the cycle count and the `Ppu`'s line and dot before the
instruction, and runs one instruction with `Console::step_instruction`. The disassembly is not compared. The first difference ends
the run with both lines printed. At the end the ROM's own verdict, `$02` (official opcodes) and
`$03` (unofficial ones), must be zero. Exit status: 0 for a match, 1 for a mismatch, 2 for bad input.

## The window (`frontend/main.cpp`)

`qnes`, built when `find_package(wxWidgets COMPONENTS core base)` succeeds (it says so and skips
otherwise; `QNES_BUILD_FRONTEND=OFF` skips it too). The classes live in `namespace qnes`. `Screen` is
a panel that keeps an RGB byte buffer, `show` converts the `copy_rgb` pixels into it, and on paint
it wraps the bytes in a `wxImage`, scales it with nearest-neighbor by the largest whole number that
fits and draws it centered on black (see View, below). `Frame` owns the `Console` (null until a ROM is opened) and a
`wxTimer` of 8 ms; on each tick `run` asks a `wxStopWatch` how many frames are due at `frames_per_second_` (60.0988 for NTSC, 50.0070 for PAL, the Cycle reference chart's; set when the console is built) a
second, runs them with `Console::run_frame` (at most 4, dropping the rest if behind) and shows the
last. `open` reads the file (`SaveFiles::read`), parses it as iNES, makes the board with `make_mapper` and
a new `Console`, and shows an error box if any of that fails. File > Open and a ROM path on the command line both
end there. The files kept for a game are `SaveFiles` (`save_files.h`, no wxWidgets in it, so it has tests):
it names them from the ROM's path and reads and writes them. `Frame` keeps one, `saves_`, which
`open` points at the ROM's absolute path and Close ROM clears; paths pass between wxWidgets and
`std::filesystem` as UTF-8 (`to_path`, `to_wx`), so a name that is not ASCII works. The battery RAM
goes in `game.sav` beside `game.nes` (`SaveFiles::battery`): `open` reads it into the new console
(`load_battery`; a missing file or one of the wrong size is ignored), and `save_battery` writes it
(`SaveFiles::write_atomically`: to `game.sav.tmp`, then a rename, so a crash leaves the old save)
when another ROM is opened, when the window closes and every 3600 frames, and writes nothing for a
board without battery RAM. The constructor is three calls: `load_settings`, `build_menus` and
`bind_events`.

Sound: `Frame` owns an `AudioOutput` (`audio.h`), and `open` turns the new console's sampling on at
its 48,000 Hz (`Apu::set_sample_rate`). At the end of each `run` the samples made are taken
(`Apu::take_samples`) and `push`ed. `AudioOutput` opens miniaudio's default playback device (mono
`f32`, which miniaudio converts to what the device wants) with a data callback that only reads an
`ma_pcm_rb` of 8192 frames: `push` is its one writer, the callback its one reader, so neither locks.
The callback plays silence until the ring holds 1600 frames (two emulation frames) and again after
it runs dry, counting that as an underrun; `push` drops what does not fit, counting it. If no
device opens `ok()` is false and `push` does nothing, so the window still runs. The pacing is the
device's: `run` runs a frame (and `push`es its samples) while `AudioOutput::queued()` is under
`audio_lead_samples` (2400, 50 ms, over the 1600 the callback primes with), at most one a tick, so every emulated frame is drawn (the timer is sometimes late, and two frames in a tick would draw only the second; the ring's three frames of lead absorb the catching up), so
the emulation speed is whatever the device consumes and the two clocks cannot drift apart. Only
without a device (`ok()` false) the stopwatch decides, from `frames_per_second_`. Pausing still
leaves a gap in the sound (the ring runs dry and primes again on resume). Not done: vsync. The picture is drawn from the 8 ms timer, whose lateness shows as
uneven draws; `wxGLCanvas::SetSwapInterval` can pace to the display, at the cost of moving `Screen`
onto OpenGL (PLAN, 9.7.3). `miniaudio.h` is compiled once, in `audio.cpp`, with its decoding, encoding, generation,
engine and resource manager turned off; the target gets it as a system include so that the strict
warnings do not reach it, and links CoreFoundation, CoreAudio and AudioToolbox on a Mac (the
others: pthreads, `dl`, `m`).

Input: `Keypad` (`keypad.h`) is given a binding of key codes to `button::` bits, and told of key-downs
and key-ups; `buttons()` is the OR of the buttons whose keys are down (a button with two keys stays
held while either is). `Screen` takes the keyboard (it is focused at start, by a click and after a
size change) and passes its `wxEVT_KEY_DOWN` and `KEY_UP` to the `Keypad` of `Frame`, and lets
unbound keys go on so menu shortcuts work; losing focus releases every key, as no key-up will come.
The bindings are a table, `controls`, which builds the `Keypad` and the controller box of Help > Controls
(F1, `show_help`) alike; `shortcut_groups` and `notes_text` give the rest of that dialog, and
`with_modifier` writes a shortcut with the Mac's command sign or `Ctrl+`. `frontend/dialogs.h` draws both
dialogs from data it is given: `show_controls` (the controller on the left, the shortcuts in boxes on the
right, the notes under them) and `show_about` (`wxID_ABOUT`, which on a Mac wxWidgets moves to the
application menu: name, version, a table of the CPU, video, boards, sound and wxWidgets, the license,
and Copy details, which puts the table on the clipboard for a bug report). `App::OnInit` sets the app name so that the menus read "qnes". They are the arrows, `X` for A, `Z` for B, Return and keypad Enter for Start, Backspace for
Select. `run` sets controller 0's buttons from `Keypad::sample` once before the frames it runs,
so input is sampled at 60 Hz or less; `sample` also reports a key pressed and released since the
last sample, so a tap is never lost. The menus are File, Machine (Pause, Reset, Pause in the background, Region, Debugger), State (Save, Load,
the slot, Resume where you left off), Sound (Mute and the volumes) and View (scale, Fit, aspect, smooth,
Toolbar, Full screen). The toolbar (`build_toolbar`) is icon-only buttons that use the menus' own ids, so
the menu handlers serve them; Pause and Mute are not toggled by a click on the button, so their handlers
flip `paused_` and `muted_` instead of reading the menu item, and `update_toolbar` swaps their icons
(pause or play, speaker or crossed speaker) and dims the buttons that need a game. View > Toolbar hides it
(kept in the settings as `/View/Toolbar`). The Machine menu has Pause (the stopwatch is paused, so
resuming does not run the frames that passed) and Reset (`Console::reset`).

With no game, `Screen::show_hint` draws a title and a few lines of text on black (what to do: open
a ROM or drop one); `show` clears it. A `FileDrop` (`wxFileDropTarget`) on the frame opens the first
dropped `.nes` file (`drop`), and File has Open Recent (a `wxFileHistory` of 8, saved with the
settings, which only stores the list: `rebuild_recent` makes the menu, each entry by file name, with its
folder after a dash when another entry has the same name, a file that has gone shown as "(missing)" and
disabled, and Clear Menu at the end; it runs when the File menu opens, so a deleted file shows at once)
and Close ROM (saves the battery RAM, drops the console, shows the hint again). `open`
reports why a ROM is refused by the `InesError` (no PRG, truncated, no header) or by the
mapper number a board is not built for. Open ROM (`choose_rom`) starts in the folder of the last ROM
opened (`rom_dir_`, kept as `/Rom/Dir`; the newest recent entry's folder before there is one) and
filters on `.nes` or `.NES`, with All files as the other choice.

State and feedback: State > Save state (F5) and Load state (F7) write and read the current slot's
file, `game.state1` to `game.state10` beside the ROM (`SaveFiles::state`; the slot is picked in Machine >
State slot or by F6 for the next, shown in the menu as "Slot 3 - 24 Dec 14:02" or "empty" from the
file's time by `update_slot_labels` each time a menu opens, and kept in the settings), through `Console::save_state` and `load_state` (written the same way as the
battery RAM); a refused state says so and leaves the game as it was. Every such
action, pause, reset and load puts a line in the status strip (in place of the game's name) with `say`, which a
timer tick (`update_status`) takes down after 4 seconds, back to the game's name, board and mapper.
The second field says No ROM, Running or Paused and the third the frames a second measured over the
last second. The fourth is `audio_text`: Audio ok, or the gaps (the device ran dry) and lost samples
(`push` found no room) since the game started or went on after a pause (`restart_measurements`),
or No sound device when `AudioOutput` could not open one. State > Resume where you left off (on by default, kept in the settings): when a game is left
(window closed, Close ROM, another ROM opened) `save_resume` writes `game.resume` beside the ROM, a
state like the slots', and `open` runs `resume` after the battery RAM is read, which loads it
and says so in the status strip; a file that does not fit (the ROM was replaced, a damaged file) is
ignored and the game starts at power-on, and Machine > Reset always starts over. A crash leaves the
older file. While the window is full screen, where the strip is hidden, `Screen` draws `say`'s message in a
dark translucent box at the bottom left (`set_toast`, cleared with the strip's message) and a
"Paused" badge at the top right while paused, through a `wxGCDC` for the alpha (`set_overlay`,
followed from `toggle_fullscreen` and each tick). File > Save Screenshot (F12, `screenshot`) writes `Screen::snapshot`, the picture at its own
256 x 240 whatever the window's scale, as `game-20261224-141502.png` in the Pictures folder's `qnes`
folder (made if missing), and names the file in the status strip. Machine > Pause in the background (off by default, kept in the settings) works through `follow_activation`, called from `wxEVT_ACTIVATE`: it pauses a running game when
the window is left and resumes it on return; `auto_paused_` marks a pause it made, so a pause the user made with Pause is never undone. Machine > Region (Automatic, NTSC, PAL; kept in the settings as `/Machine/Region`) is `region_choice_`: Automatic is `region_of` the header's timing (NTSC for iNES and "multiple"), and a Dendy ROM on Automatic is refused with a message that names the menu; a change builds the open game again in the new region (`open` on the same path), so it starts over unless a resume state of that region exists, and the strip's detail text ends with the region. Not checked by a test or by looking at the window: the frontend was built and its menu code reviewed, not run. Sound > Mute and Volume (100, 75, 50, 25 %) scale the samples in `run` before they
are pushed, so they act at once and the core does not know of them.

View (the old Size menu): 1x to 4x set the client size to that multiple of 256 x 240 (stretched by
8/7 if the aspect is corrected); "Fit to window" lets the picture take any size that fits, not only
whole multiples; "Correct pixel aspect" stretches the width by 8/7, as a television showed the
pixels; "Smooth scaling" filters bilinearly instead of nearest-neighbor; Full screen (F11, Ctrl+Cmd+F
on a Mac, Esc leaves) uses `ShowFullScreen`. A `ViewOptions` struct carries the three choices to
`Screen`. All of View and Sound, and the recent files, are stored with `wxConfig` on quit and read
back in the constructor.

## The image dump (`tools/dump.cpp`)

`qnes_dump [--region ntsc|pal] rom.nes frames out.ppm` builds a `Console` from an image of any board `make_mapper` knows and ticks it until the beam
has left the visible lines `frames` times (the scanline goes from below 240 to 240 or more), then
writes `copy_rgb` of the PPU's frame as a binary PPM (`P6`, 256 x 240). No controller yet, so it
shows what a game draws by itself. Exit status 0, or 2 for bad input. Not covered by a CTest test:
it is checked by looking at the image of a ROM. The region is `--region`, else `region_of(cart.timing)` (NTSC for iNES and for "multiple"); a ROM of Dendy timing with no `--region` is refused with exit 2. It prints `region ntsc` or `region pal` to the standard output before it runs. Checked by hand on 16 KB ROMs made for the purpose: a PAL ROM that writes `$40` to `$2001` draws the same picture as an NTSC one that writes `$20`, as the emphasis bits are exchanged.

## The blargg runner (`tests/blargg.cpp`)

An executable, `qnes_blargg [--region pal] ROM`, built only when `QNES_BLARGG_DIR` or `QNES_BLARGG_PAL_DIR` names a directory, and registered
with CTest once per `*.nes` file in the first (`blargg_<name>`) and, run as a PAL console with `--region pal`, in the second (`blargg_pal_<name>`; its ROMs are the PAL builds, as an iNES header names no region). The older ROMs (`pal_apu_tests`, `cpu_dummy_reads`) do not use `$6000` but print the result on the screen: until a ROM has signed on, about once a frame (`cpu_hz / 50` cycles) `screen_lines` reads the nametable the PPU shows (`$2000` bits 1-0; a tile is an ASCII code) with `Ppu::peek_nametable`, dropping blanks at both ends and empty lines, and `screen_verdict` takes the first line that starts "PASSED" (result 0) or "FAILED" (1), in either case; the printed lines carry the ROM's own number. A ROM that signs on is read only by the protocol. A ROM that does neither ends as "no result". The CPU clock the reset delay and the budget are counted in is the region's (1,789,773 or 1,662,607 Hz). It builds a `Console` from the ROM with
`make_mapper` (so the MMC1 multi-ROMs of `instr_test-v5` run too), wraps it in `ReportRam` (the board
plus 8 KB at `$6000`-`$7FFF` that answers only where the board drives nothing, so NROM and CNROM ROMs
can report there and MMC1's own RAM is kept) and runs
instruction by instruction, peeking at `$6000`: once `$DE $B0 $61` stand at `$6001` the ROM is
using the protocol, where `$80` means running, `$81` that it wants the reset button after 100 ms (the
runner resets the console after 200 ms), and anything below `$80` is the result. It prints the text
at `$6004` and the result. Exit status: 0 for result 0, 1 for another result, 2 for bad input, 3 if
nothing is reported within a minute of console time.

## Tests

A test is written `TEST(name) { ... }`, a function returning `bool` that registers itself in
`registry()` when the program starts. `main` runs every one, whatever the others did, prints
`FAILED: name` for each that returned `false`, and ends with the count; the exit code is 1 if any
failed. `CHECK` prints the failing line and returns `false`. A new test needs no list to be added to.

| Name | What it checks |
|---|---|
| `the_library_reports_the_project_version` | `version` equals the CMake project version |
| `the_cpu_library_is_linked` | `m6502_get_opcode_info` answers for NOP |
| `the_cpu_runs_a_program_on_a_flat_bus` | A small program on 64 KB of RAM: registers, status, result and the 20-tick cycle count |
| `the_2a03_ignores_decimal_mode` | The same program on a default CPU ends with the BCD result, so the option matters |
| `the_2a03_lxa_loads_the_operand_into_a_and_x` | `LDA #$0F; LXA #$F3` leaves A and X at `$F3` (magic `$FF`) |
| `a_poke_sets_ram_through_its_mirrors_and_does_nothing_else` | `CpuBus::poke` sets one RAM through its mirrors, leaves the data bus, and refuses `$2000`, `$4016` and `$8000` |
| `ram_is_repeated_every_800` | RAM at `$0000`, `$0800`, `$1000` and `$1800` is one RAM, and neighbours stay apart |
| `the_map_has_its_boundaries_where_it_should` | Which of 17 addresses around each boundary hold a value (none of the cartridge's, NROM having no RAM), by writing, reading elsewhere and reading back |
| `unmapped_reads_return_the_last_value_on_the_bus` | Open-bus reads return and keep the latch; driven reads replace it |
| `the_buttons_come_out_in_order_after_a_strobe` | A, Select, Up and Right held: the eight reads in order |
| `each_button_is_its_own_position` | Each of the eight bits read back at its own position |
| `after_eight_reads_an_official_controller_gives_ones` | Twenty more reads give 1 |
| `the_buttons_are_frozen_when_the_strobe_falls` | A change after the latch is not seen |
| `while_the_strobe_is_high_a_read_gives_the_current_a` | Reads shift nothing and follow A; the falling edge holds the buttons then |
| `a_new_strobe_starts_the_read_out_again` | Two reads, strobe, then all eight |
| `the_ports_read_the_two_controllers_after_one_strobe` | One `$4016` strobe latches both; `$4016` and `$4017` read their own |
| `a_port_read_has_the_bus_in_bits_7_to_5_and_zeros_in_bits_4_to_1` | `$E1`, `$E0`, `$40`: the data bus above bit 0 |
| `the_strobe_is_bit_0_only_and_a_write_to_4017_does_not_reach_the_controllers` | Bit 0 clear is no strobe; `$4017` writes change nothing |
| `peek_does_not_shift_the_controller` | `peek` of `$4016` twice leaves A and B to read |
| `the_files_are_named_for_the_rom_beside_it` | SaveFiles: `.sav`, `.resume`, `.state1` for slot 0 and `.state10` for slot 9, the stem, `clear` |
| `only_the_last_extension_is_replaced_and_a_missing_one_is_added` | `game.v2.nes` gives `game.v2.state3`; `game` gives `game.sav` |
| `a_name_that_is_not_ascii_is_kept_whole` | A name of two Chinese characters keeps them in the paths and the stem |
| `what_is_written_is_read_back_and_a_second_write_replaces_it` | Round trip, a second write, no temporary left |
| `a_temporary_left_by_a_crash_is_overwritten_not_appended_to` | A stale `a.sav.tmp` of 8 bytes does not leak into the next write |
| `an_empty_file_is_a_file` | Zero bytes written and read, `exists` |
| `a_file_that_is_not_there_or_not_a_file_cannot_be_read` | A missing file and a folder |
| `a_write_that_fails_leaves_no_temporary_and_the_target_alone` | A folder in the target's place, and a missing directory |
| `a_key_is_its_button_while_it_is_down` | Keypad: press and release of two keys, the mask each time |
| `a_snapshot_has_the_registers_and_where_the_beam_is` | After the reset sequence: PC, registers, `P` `$24`, 7 cycles, scanline 0 dot 21 |
| `a_hex_row_has_the_address_the_bytes_in_two_halves_and_the_characters` | `format_hex_row`'s layout, at 16 and 8 bytes |
| `only_memory_with_no_side_effect_is_editable` | `memory_editable`: RAM below `$2000`, any nametable or sprite byte; not registers or the cartridge |
| `the_hex_row_layout_says_where_each_byte_and_character_is` | `hex_row_layout`'s columns match `format_hex_row`, in both halves and the characters |
| `a_hex_row_wraps_at_the_top_of_the_address_space` | a row that runs past $FFFF reads from 0 |
| `each_memory_space_has_its_first_address_and_size` | `space_extent` of the CPU, nametable and sprite memories |
| `the_flag_table_names_the_status_bits_the_pane_shows` | `cpu_flags` is N V D I Z C and covers every bit but 5 and 4 |
| `a_snapshot_keeps_the_unused_bit_set_and_b_clear` | `P` of `$FF` is kept as `$EF` |
| `an_address_is_hex_with_or_without_a_prefix` | `C000`, `$c000`, `0x2002`, spaces; refuses empty, `$`, past 16 bits, non-hex, a range |
| `a_range_is_one_address_or_two_joined_by_a_dash` | One address is a range of one; backwards, a lone dash and three parts are refused |
| `a_watchpoint_reads_as_its_kind_and_range` | `R $2002`, `W $2000-$2007`, `RW $0000-$00FF` |
| `a_trace_line_is_the_state_before_each_instruction_in_the_nestest_form` | Reset, `LDA`, `STA`, `JMP`: exact lines with bytes, text, registers, PPU position and cycle |
| `a_full_trace_drops_its_oldest_lines_and_stays_in_order` | Capacity 2 over 3 instructions keeps the last two, oldest first |
| `a_trace_has_one_line_per_instruction_not_per_cycle` | 30 ticks make fewer than 30 lines, the first at `$8000` |
| `a_pattern_tile_has_its_planes_in_8_and_8_bytes_and_the_left_pixel_in_bit_7` | Row 0's two planes give colors 1, 2, 0; row 3 with both planes is color 3 across the tile's 8 pixels |
| `the_tiles_are_16_to_a_row_and_the_second_table_is_at_1000` | Tile 17 is column 1 of row 1; table 1 reads from `$1000` |
| `a_palette_is_the_backdrop_and_three_entries_of_its_own` | Palette 1 is entries 0, 5, 6, 7; palette 4 (the sprites') is 0, 17, 18, 19 |
| `a_nametable_picture_has_the_four_tables_in_order_and_each_tile_in_its_pattern` | Tiles set in each of the four tables land in their quarter; the last pixel is the fourth table's |
| `an_attribute_byte_gives_its_four_quadrants_their_palettes` | `$E4` gives palettes 0, 1, 2, 3 to the top left, top right, bottom left and bottom right of 4 by 4 tiles |
| `the_pattern_table_of_the_picture_is_the_one_asked_for` | The same tile is color 0 from table 0 and color 3 from table 1 |
| `the_scroll_window_comes_from_t_and_the_fine_x` | Coarse X, fine X, the nametable bits, coarse Y and fine Y, and the wrap past the picture |
| `a_tile_under_the_pointer_is_named_with_its_addresses_and_palette` | The tile's address, column and row, byte, its attribute's address and value, the palette; nothing outside the picture |
| `a_sprite_is_drawn_in_its_palette_with_transparent_pixels_grey` | A sprite's colors come from its own sprite palette; color 0 is grey |
| `the_flips_turn_the_sprite_across_and_down` | Attribute bits 6 and 7 turn an asymmetric tile |
| `a_tall_sprite_is_two_tiles_and_its_tile_bit_0_picks_the_table` | 8 by 16: the even tile over the next, table from bit 0, flipped down swaps the halves |
| `the_small_sprites_pattern_table_is_the_one_bit_3_of_ctrl_picks` | The same tile is empty from table 0 and solid from table 1 |
| `a_sprite_at_ef_or_below_is_hidden_and_drawn_dimmed` | `$EE` shows, `$EF` is hidden and a third as bright |
| `a_sprite_is_named_with_its_place_tile_palette_and_flags` | The line for a sprite, with and without flags and the hidden mark |
| `a_trace_as_text_is_its_lines_oldest_first_each_ended_by_a_newline` | `text()` joins the lines in order with newlines; an empty trace is empty |
| `clearing_a_trace_empties_it` | `clear` leaves none |
| `the_cpu_is_between_instructions_only_at_a_boundary` | After reset and a step, yes; one tick into `LDA #$12`, no; asking changes no register |
| `the_disassembly_lists_instructions_from_the_address_with_their_lengths` | `LDA #$12`, `STA $0200,X`, `JMP ($8010)`, `NOP` with addresses and lengths |
| `disassembling_reads_without_side_effects_and_does_not_move_the_console` | Over `$2002`: no cycle, no dot |
| `an_instruction_at_the_end_of_memory_wraps_to_zero` | From `$FFFF` the next line is at `$FFFF` plus its length, mod 64 KB |
| `a_tap_shorter_than_a_frame_is_still_seen_once` | `sample` reports a press and release between frames once, a held key each time |
| `a_key_that_is_not_bound_is_not_taken` | Unbound key: not taken, no buttons |
| `auto_repeat_does_not_stack_and_one_release_lets_go` | Three downs, one up |
| `a_button_with_two_keys_is_held_while_either_is` | Two keys for Start |
| `releasing_all_lets_go_of_every_key` | `release_all` |
| `keys_drive_the_controller_state_a_program_reads_back` | Keys through `Keypad` to controller 0 to a 6502 loop reading `$4016` into RAM |
| `a_program_reads_the_buttons_through_the_console` | A 6502 loop of eight `LDA $4016; LSR; ROR` reads the held buttons into RAM |
| `a_write_puts_its_value_on_the_bus_wherever_it_goes` | A write loads the latch, and writes to the APU placeholder and ROM change no memory |
| `the_ppu_window_is_eight_registers_repeated_to_3fff` | Writes reach `$2000`/`$2001`/`$2006` at their repeats up to `$3FFF`, and the status read at four of its addresses |
| `a_ppu_read_is_what_the_ppu_returns_and_loads_the_bus` | A read of a write-only port gives the PPU's latch, not the CPU's, and puts it on the CPU's bus |
| `peek_reads_without_effects` | `peek` returns RAM and PRG, the latch's value where nothing drives the bus (`$6000` on NROM), and leaves the bus latch and the PPU's write toggle alone |
| `the_cartridge_answers_from_4020_up` | PRG reads, the 16 KB repeat and the vectors, through the bus |
| `the_cartridge_gets_exactly_the_space_from_4020` | With a test mapper that answers everywhere: `$401F` is not the cartridge's and `$4020` is; writes reach it only from `$4020` |
| `the_cpu_sees_the_map_through_its_accesses` | A program on the CPU: a store through a RAM mirror, a load back, and `LDX $5000` reading the high address byte |
| `every_cpu_cycle_brings_three_dots` | After each of 500 ticks, the cycle number is `i` and the dots are `3 * i` |
| `the_region_defaults_to_ntsc_and_reaches_the_ppu_and_apu` | `region()` of the console, its `Ppu` and its `Apu`: NTSC by default, PAL when built so |
| `a_pal_console_runs_16_dots_to_5_cycles` | Each tick runs 3 dots, and 4 on every fifth; after `i` ticks the dots are `16 * i / 5` |
| `a_pal_oam_dma_keeps_the_dot_ratio` | Through an OAM DMA's held cycles the dots stay `16 * cycles / 5` |
| `a_pal_state_keeps_the_dot_phase` | A state saved 2/5 of a dot into a cycle group loads into a console that then runs the same dots |
| `the_pal_nmi_enters_the_handler_at_the_cycle_the_pin_and_the_polling_give` | The first frame's NMI on PAL: the pin rises in cycle 25,683, the poll is 25,684, the entry ends on 25,692 |
| `a_program_drives_the_ppu_registers` | `STA $2001` sets the mask; a `LDA $2002` loop sees the flag within a loop of line 241, dot 1, and the read clears it; reset clears the mask |
| `the_nmi_enters_the_handler_at_the_cycle_the_pin_and_the_polling_give` | NMI on from the start: the entry ends on cycle 27,404, the handler's `RTI` returns, and it does not repeat |
| `with_nmi_disabled_no_nmi_comes` | Three frames, no entry |
| `one_nmi_per_vblank` | Three entries in three frames, 29,780-29,782 cycles apart |
| `a_status_read_at_241_1_keeps_the_nmi_from_firing` | A read at (241,1) returns the flag set and the frame has no NMI; the next does |
| `a_status_read_at_241_4_is_too_late` | A read at (241,4): the NMI is taken as usual |
| `enabling_nmi_in_vblank_gives_an_immediate_nmi` | An enable in mid-vblank is taken within a few cycles (entry ends on 27,510), and an off-and-on with a cycle between is a second one |
| `a_known_program_is_counted_instruction_by_instruction` | Reset is 7 cycles and 21 dots (the nestest log's first line); then LDA, STA and JMP end at 9, 13 and 16 cycles |
| `the_line_is_asserted_while_a_source_is_and_released_when_it_clears` | A fake source: the CPU's line goes up one cycle after the source (level, held over cycles) and down one cycle after it clears |
| `the_line_is_the_or_of_all_sources` | Three sources: the line stays up until the last clears |
| `a_source_added_later_is_polled_from_then_on` | A source added mid-run counts from then on |
| `the_cpu_takes_an_irq_while_the_line_is_held_and_not_after` | The handler re-enters while held, stops once cleared |
| `a_pulse_of_one_cycle_gives_one_irq_if_it_is_seen` | A short pulse that the CPU's poll sees gives exactly one entry |
| `the_i_flag_masks_the_line` | Held through SEI, no entry; taken after CLI |
| `four_step_quarter_frame_clocks_fall_at_7457_14913_22371_and_29829` | The envelope's decay level steps at each of the four cycles |
| `four_step_half_frame_clocks_fall_at_14913_and_29829` | The length counter drops at those two |
| `the_four_step_sequence_repeats_every_29830_cycles` | `frame_cycle` wraps; the next frame clocks again |
| `the_frame_interrupt_flag_is_set_at_29828_29829_and_29830` | Clear at 29827, set at 29828, held as a level |
| `a_status_read_clears_the_flag_but_the_flag_is_set_again_over_the_next_two_cycles` | A read at 29828 clears; the two following cycles set it again; then it stays clear |
| `peeking_at_the_status_does_not_clear_the_flag` | `peek_status` twice |
| `inhibit_stops_the_flag_and_clears_it` | A `$4017` write with bit 6 clears at once and no flag follows; clearing it brings the flag back |
| `the_flag_comes_again_every_frame_once_acknowledged` | A second frame sets it again |
| `five_step_mode_has_no_flag_and_clocks_at_7457_14913_22371_and_37281` | The reset's own clocks, the steps, the gap at 29829, the extra clock at 37281, never a flag |
| `in_five_step_mode_the_sequence_is_37282_cycles` | `frame_cycle` wraps at 37282 |
| `a_4017_write_resets_the_counter_3_or_4_cycles_later_by_parity` | Even and odd cycle counts at the write |
| `a_4017_write_with_bit_7_clocks_both_units_at_the_reset` | The length counter drops at the reset, not at the write |
| `the_length_table_has_the_wikis_32_entries` | Every index, on both channels |
| `a_disabled_channel_ignores_its_length_load_and_a_cleared_enable_empties_it` | And enabling again does not give it back |
| `the_status_bits_follow_each_channels_length_counter` | Bit 0 pulse 1, bit 1 pulse 2 |
| `the_triangle_steps_through_its_32_values_one_per_period_plus_1_cpu_cycles` | Two laps of 15..0, 0..15, sampled every period+1 cycles from the first step |
| `the_triangle_stops_when_the_linear_counter_is_zero_and_holds_its_step` | The output stays where it was |
| `the_triangle_stops_when_the_length_counter_is_zero` | Same, with the linear counter nonzero |
| `the_linear_counter_reloads_then_counts_down_a_quarter_frame_at_a_time` | 5, 4, 3 at successive quarter clocks |
| `the_linear_counter_stops_at_zero_without_wrapping` | Reload value 1: 1, 0, 0, 0 |
| `the_reload_flag_stays_set_while_control_is_set_and_clears_when_it_is_not` | Control set reloads at every clock; clear counts down |
| `the_control_flag_halts_the_triangles_length_counter` | 40,000 cycles with it, then without |
| `a_triangle_period_write_sets_both_halves_and_the_reload_flag` | `$400A`/`$400B` give an 11-bit period; the length loads; the linear counter reloads |
| `a_disabled_triangle_ignores_its_length_load` | And `$4015` bit 2 clears it |
| `the_noise_shift_register_starts_at_1_and_follows_the_long_sequence` | 40 shifts against a reference step |
| `the_noise_short_mode_taps_bit_6` | 100 shifts against a reference step |
| `the_noise_long_sequence_has_32767_steps` | The reference step returns to 1 after 32767 |
| `the_noise_period_table_gives_the_cycles_between_shifts` | All 16 entries: the first shift at once, the next after the period |
| `the_pal_noise_period_table_gives_the_cycles_between_shifts` | The same for the PAL column of the wiki's table |
| `pal_four_step_quarter_and_half_clocks_fall_at_8313_16627_24939_and_33253` | PAL: the envelope's and the length counter's clocks at those cycles |
| `the_pal_frame_interrupt_flag_is_set_at_33252_and_the_sequence_is_33254_cycles` | PAL: clear at 33251, set at 33252, `frame_cycle` wraps at 33254 |
| `the_pal_five_step_sequence_clocks_at_41565_and_wraps_at_41566_with_no_flag` | PAL 5-step: the extra clock at 41565, the wrap at 41566, never a flag |
| `the_noise_output_is_zero_when_bit_0_is_set_or_the_length_is_zero` | Constant volume 15 on every cycle; length emptied through `$4015` |
| `the_noise_envelope_works_like_the_pulses` | Start, a step, restart by `$400F`, and the decay level as output |
| `the_noise_halt_flag_stops_its_length_counter_and_loops_its_envelope` | The length counter holds with halt |
| `the_status_bits_2_and_3_are_the_triangle_and_noise_length_counters` | Bit 2 triangle, bit 3 noise |
| `the_triangle_and_noise_registers_on_the_bus_reach_the_apu` | `$400B`, `$400F` and a `$4015` read through the bus |
| `the_sample_address_is_c000_plus_64_a_and_its_length_16_l_plus_1` | `$4012`/`$4013` and `$4015` start the sample at `$C040` for 33 bytes, and at `$FFC0` for 4081 |
| `the_fetch_address_wraps_from_ffff_to_8000` | The 64th byte from `$FFC0` |
| `a_status_read_shows_the_bytes_left_and_enabling_does_not_restart_a_playing_sample` | Bit 4; a second enable keeps the address and count |
| `a_sample_that_ends_sets_the_flag_only_with_the_interrupt_enabled_and_no_loop` | No flag, a flag, and a restart with loop |
| `the_flag_is_cleared_by_any_4015_write_or_a_4010_write_with_the_enable_clear` | And a status read leaves it |
| `a_4010_write_that_keeps_the_enable_leaves_the_flag` | `$8A` after `$8F` |
| `a_load_wants_a_fetch_three_cycles_after_the_4015_write` | `dma_request` is `load` on the third tick, and `supply` clears it |
| `a_full_buffer_or_a_disabled_channel_asks_for_no_load` | Both cases |
| `the_output_steps_every_period_cycles_after_eight_silent_steps` | Rate 15: the first step at tick 433, then every 54, the 9th bit onwards silent again |
| `the_output_unit_asks_for_a_reload_when_it_empties_the_buffer` | At the 8th clock, tick 379 |
| `zero_bits_step_down_and_the_level_stops_at_the_ends` | 3 stops at 1; 125 goes to 127 and stays |
| `a_4011_write_loads_seven_bits_of_the_level` | `$FF` gives 127 |
| `every_rate_index_gives_its_period_in_cpu_cycles` | All 16 entries |
| `every_pal_rate_index_gives_its_period_in_cpu_cycles` | The same for the PAL column of the wiki's table |
| `a_4015_write_that_ends_the_sample_cancels_a_load_that_is_wanted` | `dma_request` back to none |
| `the_levels_stop_at_126_and_0_and_step_by_two` | 126 does not step up; 2 steps down to 0 |
| `the_shift_register_gives_its_bits_low_first` | `$55` alternates up and down |
| `no_reload_is_asked_for_when_no_bytes_are_left` | The last byte of the sample |
| `a_load_dma_is_3_cycles_and_reloads_are_4_when_the_cpu_is_only_reading` | On the console: the first stretch of held cycles is 3, the rest 4 |
| `the_reloads_come_every_eight_steps` | 432 cycles apart |
| `a_halt_on_a_write_cycle_waits_and_changes_the_length_by_the_half_it_lands_on` | A loop with a write: no held cycle is a write, and both 3 and 4 occur |
| `the_fetched_byte_comes_from_the_sample_address_and_the_reader_steps` | The count and the address after the first fetch |
| `the_halted_cpu_repeats_a_ppu_data_read_and_each_repeat_moves_the_address` | A stretch that begins on a `$2007` read moves v by its length |
| `a_dmc_fetch_during_an_oam_dma_costs_it_two_cycles` | The OAM DMA is 513/514 plus 2 per fetch, and the fetch is on a get (even) cycle |
| `a_dmc_fetch_costs_an_oam_dma_one_two_or_three_cycles_by_where_it_lands` | A sweep of the fetch request over the whole OAM DMA, both parities: 1, 2 or 3 cycles, all three seen |
| `the_fetched_bytes_are_the_ones_at_the_sample_address` | The buffer holds the PRG byte at `$C001` after the second fetch |
| `a_dma_on_a_controller_read_clocks_it_twice` | The halt's read and the CPU's own: 6 zeros left of 8 |
| `the_sample_goes_on_after_an_oam_dma_wherever_it_lands` | 180 placements of the OAM DMA among the fetch requests |
| `the_tabulated_mixer_is_the_formula_for_every_level` | `Apu::mix` equals the formulas, as a float, for all 31 x 16 x 16 x 128 levels |
| `silence_mixes_to_zero_and_a_group_of_zeros_is_zero_not_a_division` | 0 for all zeros, and a group of zeros adds nothing |
| `the_mixer_gives_the_wikis_levels_for_each_channel_alone_and_all_at_full` | 0.1494, 0.2585, 0.2464, 0.1744, 0.5743, and 1.0 with everything at full |
| `the_pulse_channels_enter_as_their_sum_and_the_mix_is_not_linear` | 7+3 is 5+5, and 15+15 is less than twice 15 |
| `the_two_groups_add` | `mix(a..e)` is the pulse group plus the tnd group |
| `the_apus_mix_is_made_of_its_channels_levels` | `Apu::mix()` against its channels' `output()` on each of 400 cycles, the two pulses at different volumes |
| `a_sample_is_made_every_cpu_hz_over_sample_hz_cycles` | Whole and fractional steps, and 44,099-44,101 samples in a second at 44.1 kHz |
| `a_sample_is_the_mean_of_its_cycles` | 4 of 10 cycles at 1 give 0.4 |
| `a_cycle_on_a_boundary_is_split_in_proportion` | Step 2.5: 1.0, then 0.2, then 0 |
| `a_rate_of_zero_makes_nothing_and_setting_a_rate_forgets_the_partial_sample` | Disabled by 0; a new rate starts a new sample |
| `a_step_passes_at_once_through_the_filters_with_their_gains` | The first output for an input of 1 is the high-pass's gain times the low-pass's |
| `setting_the_rate_again_starts_the_filters_afresh` | The same first output again |
| `the_high_pass_removes_a_constant_level` | A constant 0.7 is below 1e-4 after a second |
| `the_low_pass_halves_the_highest_frequency_and_the_high_pass_leaves_it` | +1, -1 alternating comes out at about 0.5 |
| `a_tone_well_inside_the_band_passes_nearly_whole` | 1 kHz at 44.1 kHz keeps its amplitude |
| `the_apu_makes_no_samples_until_asked_and_then_one_per_period` | None before `set_sample_rate`; a second of cycles gives 44,100; the triangle's DC is filtered out; a step in the DMC level is heard; 0 stops it |
| `a_frame_of_the_console_makes_its_share_of_samples` | A second frame at 48 kHz gives about 799 samples |
| `a_pal_frame_of_the_console_makes_its_share_of_samples` | A PAL console's frame (33,247.5 cycles at `pal_cpu_hz`) at 48 kHz, and `clock_hz()` is the PAL clock |
| `a_halt_written_before_the_length_clock_stops_it_and_one_written_in_or_after_its_cycle_does_not` | NTSC and PAL, all four length channels: a halt set (and one cleared) one cycle before, in, and one cycle after the half-frame clock |
| `a_length_load_in_the_cycle_of_the_clock_is_ignored_if_the_clock_changed_the_counter` | The same grid for a load, onto counter 6 (before: clocked; in the cycle: ignored; after: stands) and onto 0 (taken in the cycle) |
| `a_write_in_a_length_clocks_cycle_does_not_block_the_next_cycles_load` | The block ends with the cycle |
| `the_five_step_sequences_length_clock_orders_writes_the_same_way` | A load in the 5-step sequence's last clock is ignored |
| `the_halt_flag_stops_the_length_counter` | 40,000 cycles with it, then without |
| `the_length_counter_stops_at_zero` | A load of 2, three frames |
| `constant_volume_is_the_output_and_the_envelope_decays_otherwise` | `output()` for each, and the divider period V+1 |
| `the_envelope_loops_to_15_with_the_halt_flag_and_stops_at_0_without` | 16 quarter clocks with V = 0 |
| `a_write_to_the_high_period_register_restarts_the_envelope` | The decay level returns to 15 |
| `the_duty_waveforms_come_out_as_the_wiki_gives_them` | All four, step by step, 17 timer clocks apart |
| `the_sequencer_steps_every_period_plus_1_apu_cycles` | The one high entry of duty 0 lasts 18 CPU cycles at period 8 |
| `a_period_under_8_silences_the_channel` | 7 is silent, 8 sounds |
| `negate_adds_the_ones_complement_on_pulse_1_and_the_twos_complement_on_pulse_2` | The new period after one sweep clock |
| `a_sweep_that_adds_raises_the_period_by_period_shifted` | `$100` to `$140` |
| `the_sweep_divider_runs_period_plus_1_half_frames_and_reloads_on_a_write` | Divider period 2: changes at the 1st and 4th clocks |
| `a_shift_of_0_or_a_disabled_sweep_never_changes_the_period` | Five half-frame clocks |
| `a_target_above_7ff_silences_the_channel_and_blocks_the_update` | The period stays, the output is 0 |
| `a_sweep_write_reloads_the_divider_at_the_next_half_frame` | A `$4001` write mid-count restarts the divider count |
| `a_target_of_exactly_800_silences_but_7ff_does_not` | Periods `$3FF` and `$400` with shift 0 |
| `a_length_counter_of_zero_silences_the_channel` | `set_enabled(false)` takes the output to 0 |
| `a_period_high_write_restarts_the_sequencer_and_the_envelope_divider` | Back to step 0; the divider reloaded |
| `status_reads_leave_bit_5_to_the_data_bus_and_do_not_load_it` | Through the bus: bit 5 from the latch, and the latch unchanged |
| `a_4017_read_is_still_the_second_controller` | A button of controller 2 reads through `$4017` |
| `register_writes_on_the_bus_reach_the_apu` | `$4007` and `$4015` |
| `the_frame_interrupt_reaches_the_cpu_once_a_frame_when_it_is_acknowledged` | A handler that reads `$4015` and counts runs twice in two frames |
| `with_the_inhibit_bit_set_the_cpu_is_never_interrupted` | `$4017` = `$40` then CLI: the handler never runs |
| `a_dma_stalls_the_cpu_for_513_or_514_cycles_by_parity` | Two programs whose `STA $4014` fall on cycles of each parity: 513 held cycles on even, 514 on odd |
| `the_program_resumes_after_the_dma_and_the_dots_kept_running` | 3 dots per held cycle; the instruction after the write then runs (LDX sets X) |
| `the_page_is_copied_to_oam_from_oamaddr_and_wraps` | A RAM page with OAMADDR `$10`: 256 bytes in order with wrap, OAMADDR back at `$10` |
| `the_source_page_is_the_value_written` | Page `$80`, the cartridge's, copied |
| `other_writes_hold_nothing` | `$4015` and `$4013` writes hold no cycle |
| `a_frame_ends_as_the_beam_leaves_the_visible_lines` | `run_frame` stops at line 240 within the cycle's dots, twice, a frame about 89,342 dots apart |
| `a_new_console_starts_by_itself` | Power-on is a reset: no `reset()` call, and the first instruction is the one at the vector |
| `a_pin_raised_in_a_cycle_is_seen_by_that_cycles_poll` | With the NOPs on odd cycles, the NMI entry is 27,397-27,403: the poll sees the pin raised by its own cycle's dots |
| `a_later_reset_does_not_restart_the_clock` | A second reset adds its 7 cycles and 21 dots to the running totals |
| `starts_at_the_top_left_with_vblank_clear` | Power-on position and the first tick |
| `a_line_is_341_dots_and_a_frame_262_lines` | The wrap at dot 340 and line 261, and 89,342 dots per frame |
| `vblank_rises_at_241_1_and_falls_at_261_1` | The dot of each vblank event over two frames, 6820 dots apart, one frame between repeats |
| `without_rendering_no_frame_is_short` | Five frames, each 89,342 dots, with rendering off |
| `with_rendering_every_other_frame_is_one_dot_short` | The 89,341 and 89,342 alternation, and (339,261) followed by (0,0) |
| `a_pal_frame_is_312_lines_with_vblank_70_lines_long` | PAL: 106,392-dot frames, vblank rises at (241,1) and falls at (311,1), 70 lines later; an NTSC `Ppu` still has 262 lines |
| `a_pal_ppu_drops_oam_writes_in_lines_265_to_310` | PAL: stored on (264,340), dropped on lines 265, 266, 288 and 310 with `oam_addr` unmoved, rendering off or on, stored again on line 311 |
| `an_ntsc_ppu_stores_oam_writes_through_vblank` | NTSC: stored on lines 241, 250 and 260 |
| `a_pal_frame_has_no_skipped_dot_with_rendering_on` | PAL with rendering on: four full frames, and (339,311) is followed by (340,311) |
| `the_skip_sees_a_rendering_switch_three_dots_late` | A switch on or off at dot 337 of the pre-render line is seen by the skip, one at dot 338 is not; one at dot 340 does nothing |
| `rendering_is_on_with_background_or_sprites` | Mask bits 3 and 4 turn rendering on; the other six bits do not |
| `control_and_mask_keep_what_was_written` | `$2000` and `$2001` hold their bytes independently |
| `the_latch_decays_to_zero` | A latch of `$FF` still reads `$FF` at `io_decay_dots` and 0 a dot later |
| `a_read_of_a_write_only_port_does_not_refresh_the_latch_but_a_write_does` | Reads let it decay; a write at half time restarts it |
| `each_bit_of_the_latch_decays_from_when_it_was_last_set` | Bits set at different times decay at different times |
| `a_palette_read_refreshes_the_low_six_bits_of_the_latch_only` | After two thirds of the time a palette read keeps bits 5-0; bits 7-6 go at the next |
| `the_io_latch_is_what_write_only_ports_return` | Every register write, `$2002`'s included, loads the latch, and write-only reads return it |
| `a_status_read_returns_the_flag_over_the_latch_and_clears_it` | `$9F`, then the flag on the latch, then `$1F` once cleared; bits 6 and 5 stay clear |
| `the_status_read_clears_the_write_toggle_and_the_others_do_not` | `$2005`/`$2006` flip the toggle; `$2000`, `$2001`, `$2003` and other reads do not; `$2002` clears it |
| `the_vblank_race` | A read at (241,0) returns it clear and the flag never rises; at (241,1)-(241,3) it returns it set and clears it; from (240,340) nothing special |
| `a_status_read_after_the_flag_has_fallen_changes_nothing_else` | A read on the pre-render line, with the flag clear, returns bit 7 clear |
| `reset_clears_control_mask_toggle_and_flag_and_puts_the_beam_at_the_origin` | What `reset` touches: the flag clears and the beam goes to (0,0) and runs on |
| `the_nmi_line_rises_two_dots_after_the_flag_and_falls_with_it` | The pin down until dot 3 of line 241, up through vblank, down at the pre-render clear |
| `without_the_enable_bit_the_pin_stays_down` | Two frames with `$2000` bit 7 clear |
| `a_status_read_in_the_first_three_dots_cancels_the_nmi` | Reads at (241,0), (241,1) and (241,2) keep the pin down for good; at (241,3) it is up and a read drops it |
| `enabling_nmi_during_vblank_raises_the_pin_at_once` | The write that sets bit 7 raises it, clearing drops it, a new enable is a new edge, and a cleared flag keeps it down |
| `disabling_before_the_pin_rises_cancels_it` | Clearing bit 7 in the two dots before the pin |
| `a_write_that_keeps_nmi_enabled_does_not_raise_the_pin_early` | A modeled corner: a write with bit 7 still set in the delay window does not hurry the pin |
| `reset_drops_the_pin` | `reset` takes the pin down, and with the flag cleared it stays down |
| `writes_to_the_four_registers_are_ignored_until_the_window_ends` | Writes at 88,999 dots change nothing but the latch; at 89,000 they count |
| `an_ignored_write_does_not_flip_the_toggle` | A `$2006` and a `$2005` write in the window leave the toggle clear; the next `$2006` pair is first then second |
| `the_window_does_not_cover_the_other_ports` | `$2003`, `$2004` and `$2007` writes count in the window |
| `reset_starts_the_window_again` | After the window, `reset` restores it, and a write after its length counts |
| `the_pal_window_ends_at_its_own_pre_render_line` | `write_ignore_dots` at construction for PAL |
| `oam_data_stores_and_increments_the_address_on_a_write_only` | `$2003`, a `$2004` write moves on, a read does not, the 8-bit wrap, and the read loads the latch |
| `oam_attribute_bits_2_to_4_read_as_zero` | Eight bytes of `$FF`: every third byte of four reads `$E3` |
| `a_control_write_sets_the_nametable_bits_of_t` | `$2000` bits 1-0 become `t` bits 11-10 and nothing else changes |
| `the_two_scroll_writes_fill_t_and_fine_x` | The bit layout of both `$2005` writes with distinct patterns, `v` untouched |
| `the_two_address_writes_fill_t_and_then_v` | The first `$2006` write clears `t` bit 14 and ignores bits 7-6; `v` loads on the second |
| `a_status_read_makes_the_next_address_write_a_first_one` | `$2002` resets the toggle between the two writes |
| `data_reads_are_one_behind_and_advance_the_address` | Priming read, then the bytes in order, and `v` after each |
| `a_write_does_not_touch_the_read_buffer` | Writes between reads leave the buffer alone |
| `control_bit_2_makes_the_address_step_by_32` | Writes and reads both step by 32, and by 1 again after clearing |
| `the_address_wraps_at_15_bits_and_the_port_uses_14` | `v` past `$3FFF` goes to `$0000` in the PPU's space but keeps counting to 15 bits |
| `nametable_memory_is_two_kilobytes_with_the_upper_range_mirrored` | `$3123` is `$2123` |
| `the_background_is_the_tables_looked_up_with_no_scroll` | A frame of noise tables (patterns, two pages, palette) equals a reference that looks each pixel up in the arrays |
| `the_second_pattern_table_is_chosen_by_control_bit_4` | The same with `$2000` bit 4 |
| `horizontal_scrolling_moves_the_picture_across_the_tables` | Fine and coarse X scroll values, the right edge into the next table (vertical mirroring) |
| `the_control_nametable_bits_choose_the_starting_table` | `$2000` bits 1-0, under both arrangements |
| `vertical_scrolling_moves_the_picture_down_the_tables` | Fine and coarse Y scroll values, rows past 29 into the table below (horizontal mirroring) |
| `both_scrolls_together_and_a_far_table` | X 250, Y 235, table 3 and pattern table 1 at once |
| `with_rendering_off_the_frame_is_the_backdrop_and_v_stays` | A frame with `$2001` = 0 is palette entry 0 everywhere and `v` is not touched |
| `with_only_sprites_on_v_steps_and_the_background_is_not_drawn` | `$2001` bit 4 alone steps `v` and draws the backdrop |
| `v_steps_at_the_dots_the_wiki_gives` | `v` at dots 7, 8, 16, 255, 256, 257, 328, 336 and the next line's 8 |
| `y_wraps_at_row_29_with_a_table_switch_and_at_31_without` | Row 29 goes to row 0 of the next table, row 31 to row 0 of the same, with nothing carried |
| `the_pre_render_line_copies_the_vertical_bits_from_dot_280` | `v`'s vertical bits equal `t`'s from dot 280 and not at 279 |
| `the_leftmost_8_pixels_are_hidden_unless_mask_bit_1_shows_them` | Whole frames with `$2001` = `$08` and `$0A`, with and without fine X |
| `with_rendering_off_v_in_the_palette_draws_that_entry` | Frames of one color for v = `$3F1F`, `$3F08`, `$3F14` (the mirror) and `$2345` (the backdrop) |
| `with_rendering_on_v_in_the_palette_is_not_drawn` | With only sprites on, v at `$3F05` still gives the backdrop |
| `a_data_access_while_rendering_steps_x_and_y_together` | A `$2007` read and write at line 0 dot 100 move v `$000E` to `$100F` to `$2010` with `$2000` bit 2 set; pre-render the same; vblank +32 |
| `a_data_access_with_the_picture_off_steps_as_usual` | +1, then +32 after `$2000` bit 2 |
| `the_documented_split_sequence_sets_t_and_v` | `$2006` `$04`, `$2005` `$3E`, `$2005` `$7D`, `$2006` `$EF`: t after each, v = t = `$64EF`, fine X 5, and a later `$2000` write moves t only |
| `the_documented_split_moves_the_picture_below_the_line` | That sequence at line 100 dot 260: lines 101 on are the reference picture from (381, 62) |
| `turning_rendering_off_mid_frame_freezes_v_and_shows_the_backdrop` | `$2001` = 0 at line 50: v is frozen to the frame's end and lines below are the backdrop |
| `a_frame_of_8x8_sprites_matches_the_reference` | 64 noise sprites, over 8 on many lines, with noise patterns and palette, in both pattern tables, against a reference that lists each line's first 8 in OAM order |
| `a_frame_of_8x16_sprites_matches_the_reference` | The same with `$2000` bit 5: the tile's bit 0 picks the table, flips swap the halves |
| `the_left_edge_hides_sprites_unless_mask_bit_2_shows_them` | The same frames with `$2001` bit 2 clear |
| `the_evaluation_copies_the_sprites_in_range_in_order` | Which of five sprites the secondary OAM holds at line 50, dot 256, at the edges of the range |
| `the_evaluation_of_8x16_sprites_takes_16_lines` | The range edge with `$2000` bit 5 |
| `only_eight_sprites_are_kept_and_a_ninth_sets_the_overflow_flag` | Nine in range: the flag is set at that line's dot 256, the ninth is not copied, a read keeps the flag, the pre-render line's dot 1 clears it |
| `the_overflow_search_walks_diagonally_and_misses_some_ninth_sprites` | A ninth at the Y byte of entries 8 to 12, and a tile, attribute or X byte in range at entries 9 to 11 |
| `sprites_go_over_or_behind_the_background_and_the_first_wins` | Priority bit, palette bits, overlapping sprites, a transparent pixel letting the next through |
| `no_sprite_is_drawn_on_the_first_line` | A sprite found on line 239 is not drawn on line 0 |
| `the_background_hides_nothing_when_it_is_off` | A behind sprite with the background off |
| `sprite_zero_hit_is_raised_the_dot_after_the_pixel` | x = 0, 100 and 250: line 51, dots 2, 102 and 252 |
| `sprite_zero_hit_needs_both_pixels_opaque_and_the_right_x` | Transparent background or sprite, x = 255 (no hit) and 254, with the sparse and a solid background |
| `sprite_zero_hit_ignores_priority_and_needs_the_mask` | Behind still hits; no sprites, no background, either left edge hidden: no hit |
| `only_sprite_zero_makes_the_hit` | Sprite 1 on the same pixels |
| `a_transparent_sprite_zero_gives_no_hit_for_the_sprite_over_it` | Sprite 0 blank and sprite 1 solid on the same pixels over a solid background: no hit, and the pixel is drawn |
| `the_hit_stays_until_the_pre_render_line_and_a_read_does_not_clear_it` | Flag at dot 102, kept at pre-render dot 0, cleared at dot 1 |
| `oam_data_during_rendering` | `$FF` on dot 30, the byte on dot 100, a write ignored, `oam_addr` 0 at dot 300, normal in vblank |
| `the_greys_have_equal_channels_and_rise_with_the_column` | `$00`-`$30` have R = G = B, rise, and `$20` = `$30` = white |
| `black_is_black_in_every_column_e_and_f_and_below_black_clips` | `$xE`, `$xF`, `$0D` and `$1D` are `000000` |
| `the_hues_are_where_the_nes_has_them` | Blue, red, green, cyan and yellow hues have the dominant channels they should |
| `the_table_keeps_this_profiles_values` | Ten pinned entries of this generator, to see a constant change |
| `the_index_wraps_at_512` | `rgb(entry + 512)` is `rgb(entry)` |
| `emphasis_darkens_the_others_and_leaves_columns_e_and_f_alone` | Single bits only lower the other channels, all three lower every one, `$xE`/`$xF` unchanged |
| `each_emphasis_bit_raises_its_own_color_over_the_others` | The tinted grey leads in the bit's color |
| `greyscale_keeps_the_column_of_the_color_and_leaves_the_palette` | Frame pixel `$2A` becomes `$20`, `$16` `$10`, `$0F` `$00` |
| `emphasis_bits_go_with_the_pixel_above_the_color` | `$2001` bits 5-7 land in frame bits 6-8 |
| `pal_exchanges_the_red_and_green_emphasis_bits` | On a PAL `Ppu` mask bit 5 lands in frame bit 7 (green) and bit 6 in frame bit 6 (red), blue as before; the same RGB as NTSC's for the same color |
| `copy_rgb_fills_the_callers_buffer_from_the_frame` | A whole frame of one emphasized backdrop color |
| `each_arrangement_shares_the_tables_it_should` | All five arrangements: a byte per table at five offsets (tile, attribute, last), read back through the table and through `$3000` |
| `poking_a_nametable_lands_where_the_arrangement_says_and_changes_nothing` | `poke_nametable` stores through the mirroring and leaves `v` alone |
| `poking_sprite_memory_sets_the_byte_as_stored` | `poke_oam` sets any byte, attribute bits 2-4 included, and leaves `oam_addr` |
| `peeking_the_pattern_tables_and_palette_touches_nothing` | `peek_pattern` and `peek_palette` tell the board no address; the sprite backdrop reads as the background's |
| `peeking_at_a_nametable_reads_as_the_port_does_and_changes_nothing` | `peek_nametable` equals the `$2007` read on all five arrangements; a peek between two reads leaves `v` and the buffer alone |
| `every_byte_of_four_tables_is_its_own` | 4,096 distinct bytes on a four-screen board |
| `the_single_screen_boards_use_different_tables` | Low and high are separate tables; each shows all four addresses |
| `changing_the_arrangement_keeps_the_memory` | Vertical to horizontal: the same two tables, rewired |
| `a_cartridge_decides_through_its_mirroring` | An NROM board with vertical or horizontal in its header |
| `the_palette_is_32_bytes_repeated_with_four_mirrored_backdrops` | All 32 entries, the four backdrop mirrors in both directions, the repeats at `$3F20` and `$3FE0`, and 6-bit entries |
| `a_palette_read_is_immediate_and_the_buffer_takes_the_nametable_beneath` | The latch in bits 7-6, the buffer from `$2Fxx`, and a stored byte of eight bits reads as 6 |
| `greyscale_masks_palette_reads_and_not_writes` | `$2001` bit 0 ANDs reads with `$30`; the stored entry is unchanged |
| `without_a_cartridge_the_pattern_tables_are_empty` | A `Ppu` built with no board: reads 0, writes lost |
| `a_plain_image_is_located` | Mapper, mirroring, and that `prg` and `chr` hold the right bytes |
| `no_chr_rom_means_chr_ram` | CHR size 0 gives `chr_ram` and an empty `chr` |
| `battery_trainer_and_four_screen_flags` | The battery and trainer flags, the trainer bytes, and four-screen over vertical |
| `the_mapper_comes_from_both_flag_bytes` | The two nibbles, and the junk-bytes rule |
| `extra_bytes_after_the_chr_rom_are_ignored` | Trailing bytes do not matter |
| `an_nes_2_0_header_gives_a_12_bit_mapper_and_a_submapper` | Byte 8's nibbles, no junk-bytes rule, and the same bytes read as iNES |
| `an_nes_2_0_header_keeps_the_flags_and_the_data_layout_of_ines` | Mirroring, battery, trainer, PRG and CHR placement, CHR RAM when CHR is 0 |
| `an_nes_2_0_size_can_be_an_exponent_and_a_multiplier` | The `$F` form for PRG, CHR or both, `M` = 3, and two 2^63 sizes that would wrap to 0 |
| `an_nes_2_0_size_has_a_high_nibble_of_units` | The high nibbles of byte 9 count, and a zero PRG is `no_prg` |
| `an_nes_2_0_header_gives_the_timing_from_byte_12` | The low two bits of byte 12 are NTSC, PAL, multiple and Dendy; the other bits do not matter |
| `an_nes_2_0_header_gives_the_ram_sizes_from_bytes_10_and_11` | For each nibble 0 to 15: none for 0, else `64 << n`, in the right one of the four fields (low nibble volatile, high nibble battery-backed; byte 10 PRG, byte 11 CHR) |
| `an_nes_2_0_ram_size_of_7_is_8_kb_and_of_9_is_32_kb` | `$97` in byte 10 is 8 KB of RAM and 32 KB of NVRAM |
| `an_ines_header_gives_no_ram_sizes_whatever_bytes_10_and_11_hold` | An iNES header leaves all four sizes 0 |
| `an_ines_header_is_ntsc_whatever_byte_12_holds` | An iNES header with a nonzero byte 12 is `Timing::ntsc` |
| `a_timing_maps_to_the_region_the_console_has_for_it` | `region_of`: NTSC, PAL, NTSC for multiple, none for Dendy |
| `bad_images_are_rejected` | Short files, bad magic and no PRG, each leaving the output untouched |
| `truncated_images_are_rejected` | A file one byte short of its CHR, of its PRG, header only, and short once the trainer counts |
| `prg_32k_is_mapped_straight` | `$8000` and `$FFFF` read the first and last PRG byte, `$C000` the middle one |
| `prg_16k_repeats_in_the_upper_half` | `$8000 + n` and `$C000 + n` read the same byte, vectors included |
| `below_the_prg_the_board_drives_nothing` | `$4020`, `$5000`, `$5FFF`, `$6000` and `$7FFF` read as empty |
| `there_is_no_prg_ram` | A write anywhere from `$4020` to `$7FFF` is lost and the address still reads as empty; the ROM is untouched |
| `writes_to_the_prg_rom_change_nothing` | Writes to PRG leave reads unchanged |
| `chr_rom_reads_and_ignores_writes` | CHR ROM bytes, and that a PPU write does not change them |
| `chr_ram_is_written_and_read_back` | CHR RAM starts at zero, keeps what is written, and is per board |
| `mirroring_is_the_headers` | The arrangement comes from the cartridge |
| `uxrom_starts_on_bank_0_and_fixes_the_last_at_c000` | Reset bank, the fixed last bank, the bytes at the seams |
| `uxrom_register_switches_8000_bank_from_any_address_in_rom_space` | Writes at `$8000`, `$A123` and `$FFFF` all switch `$8000`; `$C000` stays |
| `uxrom_with_16_banks_uses_four_bits` | Bank 12 of 16 (UOROM) |
| `uxrom_bank_numbers_wrap_and_writes_below_8000_do_nothing` | 9 of 8 is 1; writes at `$7FFF` and `$6000` change nothing and read as open bus |
| `uxrom_chr_is_ram_and_the_header_decides_mirroring` | CHR RAM keeps a write; mirroring is the header's |
| `uxrom_refuses_other_images` | Wrong mapper, one bank, 16 KB of CHR ROM; 8 KB of CHR ROM is accepted |
| `cnrom_prg_is_unbanked_and_a_16k_rom_repeats` | 32 KB straight, 16 KB repeated, the register leaves PRG alone |
| `cnrom_register_selects_the_8k_chr_bank` | Each bank's first and last byte; the high bits drop away |
| `cnrom_chr_is_rom_and_the_header_decides_mirroring` | A PPU write changes nothing |
| `cnrom_refuses_other_images` | Wrong mapper, 64 KB of PRG, CHR RAM, 2 KB of CHR ROM |
| `submapper_2_ands_a_register_write_with_the_rom_byte_there` | UxROM, CNROM and AxROM with submapper 0, 1 and 2: only 2 ANDs the value with the ROM byte at the address (bank, CHR bank, nametable) |
| `axrom_register_selects_a_32k_bank_and_ignores_the_other_bits` | Banks 0-2, bits 7-5 and 3 ignored, wrap, open bus below `$8000` |
| `axrom_uses_three_bits_for_up_to_8_banks_and_not_bit_3` | Bank 5 of 8; bit 3 ignored, also on a 16-bank image |
| `axrom_bit_4_picks_the_single_screen_table` | `single_low` at start, `single_high` with bit 4, and back |
| `axrom_chr_is_ram` | A CHR write is read back |
| `axrom_refuses_other_images` | Wrong mapper, PRG not a multiple of 32 KB, CHR ROM of 16 KB |
| `gxrom_starts_on_banks_0_and_the_register_names_both` | Bank 0 of each at start; `$21` gives PRG 2 and CHR 1, `$13` PRG 1 and CHR 3, from any address |
| `gxrom_ignores_the_unused_bits_and_writes_below_8000` | Bits 2, 3, 6 and 7 set change nothing; writes below `$8000` do nothing; `$6000` is open bus |
| `gxrom_bank_numbers_wrap_on_the_smaller_mhrom` | 64 KB of PRG and 16 KB of CHR: value 3 gives bank 1, value 2 bank 0 |
| `gxrom_chr_is_rom_and_the_header_decides_mirroring` | Horizontal stays so after a write; a CHR write changes nothing |
| `sa008a_register_names_a_32k_prg_bank_with_bit_3_and_an_8k_chr_bank_with_bits_0_to_2` | `$0B` is PRG 1 and CHR 3; the register answers anywhere in `$8000`-`$FFFF` |
| `sa008a_ignores_the_high_bits_and_writes_below_8000` | Bits 4-7 do nothing; `$4100` (mapper 79's address) and `$7FFF` do nothing; no PRG RAM |
| `sa008a_writes_have_bus_conflicts_with_the_rom` | A write is ANDed with the ROM byte at its address |
| `sa008a_bank_numbers_wrap_on_smaller_images` | 32 KB of PRG and 16 KB of CHR: the banks wrap |
| `sa008a_chr_is_rom_and_the_header_decides_mirroring` | A CHR write does nothing; the register leaves the mirroring |
| `sa008a_refuses_other_images` | Wrong mapper, 16 KB of PRG, CHR RAM; 8 KB of CHR is accepted |
| `gxrom_refuses_other_images` | Wrong mapper, 16 KB of PRG, CHR RAM; 8 KB of CHR is accepted |
| `color_dreams_register_is_cccc_llpp_and_the_lockout_bits_do_nothing` | `$37` is CHR 3, PRG 3; `$F1` CHR 15, PRG 1; `$7FFF` does nothing |
| `color_dreams_has_bus_conflicts_only_on_submapper_2` | The same write gives CHR 1 without and CHR 0 with the AND |
| `color_dreams_refuses_other_images` | Wrong mapper, 16 KB of PRG, CHR RAM |
| `bnrom_register_names_a_32k_prg_bank_and_chr_is_ram` | Banks 2 from `$02` and `$FE`; CHR RAM holds a write |
| `bnrom_refuses_nina_001_and_other_images` | Submapper 1, CHR ROM over 8 KB, another mapper; 8 KB of CHR accepted |
| `bnrom_has_bus_conflicts_on_submapper_2` | `$03` over `$FF` gives bank 3; `$01` over bank number 3 gives 1 |
| `camerica_switches_8000_and_fixes_the_last_bank_at_c000` | `$C000` and `$FFFF` write, four bits wrapped, `$9000` and `$BFFF` do nothing |
| `camerica_submapper_1_has_the_single_screen_register_at_8000_to_9fff` | Header's mirroring until written; bit 4 picks the nametable; `$A000` is no register |
| `camerica_refuses_other_images` | Another mapper, 16 KB of PRG, CHR ROM over 8 KB |
| `nina_006_register_is_at_4100_to_5fff_with_the_wikis_address_mask` | `$4100`, `$5FFF`, `$4101` in; `$4000`, `$4200`, `$4020`, `$6100`, `$7100`, `$8000`, `$FFFF` out |
| `nina_006_refuses_other_images` | CHR RAM, 16 KB of PRG, another mapper |
| `jf11_register_is_at_6000_to_7fff_and_names_32k_of_prg_and_8k_of_chr` | `$23` and `$3F`; `$8000` and `$5FFF` do nothing; `$6000` reads open bus |
| `jf11_refuses_other_images` | CHR RAM, 16 KB of PRG, another mapper |
| `mapper_180_fixes_the_first_bank_at_8000_and_switches_c000` | `$8000` stays bank 0; three bits at `$C000` |
| `mapper_180_writes_have_bus_conflicts_with_the_rom` | `$05` over `$FF` gives 5; `$06` over bank number 0 gives 0 |
| `mapper_180_refuses_other_images` | Mapper 2, 16 KB of PRG, CHR ROM over 8 KB |
| `make_mapper_picks_the_board_by_number_and_refuses_the_rest` | 0, 1 and a 32 KB mapper 66 give a board; 5, 9 and a 16 KB mapper 66 give null |
| `it_starts_with_the_last_bank_fixed_at_c000` (MMC1) | Power-on: bank 0 at `$8000`, the last at `$C000` |
| `a_register_loads_on_the_fifth_write_low_bit_first` | Four writes change nothing; 0b01111 then 0b00010 land as 15 and 2 |
| `the_address_of_the_fifth_write_names_the_register` | Four writes to `$E000`, the fifth to `$C000`: CHR 1 changes, PRG does not |
| `a_write_with_bit_7_empties_the_shift_register_and_sets_prg_mode_3` | A reset after 3 bits: five fresh ones make the value; `$C000` is the last bank again |
| `a_reset_leaves_the_mirroring_and_chr_mode_alone` | Horizontal and 4 KB CHR survive it |
| `prg_modes_0_and_1_switch_32k_and_ignore_the_low_bit` | 5 gives banks 4 and 5; 6 gives 6 and 7 |
| `prg_mode_2_fixes_the_first_bank_and_switches_c000` | Bank 0 at `$8000`, the register's at `$C000` |
| `prg_mode_3_fixes_the_last_bank_and_switches_8000` | The register's at `$8000`, the last at `$C000`; 11 of 8 is 3 |
| `the_control_register_sets_the_mirroring` | 0 to 3: single low, single high, vertical, horizontal |
| `chr_8k_mode_uses_bank_0_with_its_low_bit_ignored` | CHR 0 of 3 gives 4 KB banks 2 and 3; CHR 1 unused; wrap |
| `chr_4k_mode_has_two_banks` | CHR 0 and CHR 1 each own half |
| `chr_ram_is_8k_in_either_mode_and_writes_follow_the_banks` | Writes and reads agree in both modes |
| `prg_ram_is_8k_at_6000_and_nothing_is_below` | Stores and returns every byte; `$5FFF` is open bus |
| `snrom_chr_bank_0_bit_4_disables_the_prg_ram` | With 8 KB of NVRAM and CHR RAM: open bus and lost writes while the bit is set, the old byte back after |
| `snrom_follows_chr_bank_0_in_4k_mode_too` | In 4 KB CHR mode CHR bank 1's bit does nothing and bank 0's disables |
| `without_sizes_chr_bank_0_bit_4_leaves_the_prg_ram_on` | The same board from an iNES header keeps its RAM |
| `the_disable_is_only_for_8_kb_boards_with_chr_ram_and_a_256_kb_rom_or_less` | CHR ROM and a 512 KB ROM (SUROM, where the bit is the PRG half) keep the RAM on |
| `sorom_chr_bank_0_bit_3_picks_one_of_two_ram_banks` | 16 KB: bit 3 picks the bank, bit 2 and bit 4 do nothing to the RAM |
| `the_two_kinds_of_ram_in_the_header_add_up` | 8 KB of RAM and 8 KB of NVRAM are SOROM's 16 KB, all saved |
| `sxrom_chr_bank_0_bits_3_and_2_pick_one_of_four_ram_banks` | 32 KB: four banks hold their own bytes; `save_ram` is 32 KB and a 8 KB load is refused |
| `the_ram_bank_follows_chr_bank_0_in_4k_mode_too` | SXROM in 4 KB CHR mode |
| `a_board_with_chr_rom_does_not_bank_its_ram_by_bits_3_and_2` | 16 KB of RAM with CHR ROM stays one bank |
| `other_header_sizes_give_the_8_kb_board` | 0, 4 KB and 64 KB leave 8 KB, unbanked |
| `a_state_holds_every_ram_bank_and_the_one_showing` | All four banks of an SXROM and the bank in view come back from a state |
| `a_write_on_the_next_cycle_is_ignored` | A run of three consecutive writes counts once |
| `a_reset_on_the_next_cycle_is_not_ignored` | The bit-7 write one cycle after another still resets |
| `a_512k_rom_takes_its_outer_half_from_chr_bank_0_bit_4` | The half applies to the fixed bank too |
| `prg_mode_2_on_a_512k_rom_fixes_the_first_bank_of_the_chosen_half` | Bank 0 or 16 at `$8000` |
| `the_console_reports_every_cpu_cycle_to_the_board` | A counting board sees one call per tick |
| `a_battery_board_saves_its_prg_ram_and_loads_it_back` | Two writes to `$6000` and `$7FFF` come back from `save_ram` and into a new board |
| `load_ram_refuses_bytes_of_the_wrong_size_and_changes_nothing` | 8191, 8193 and 0 bytes: false, RAM as it was |
| `a_board_without_a_battery_has_nothing_to_save` | No battery flag, or a board with no RAM to keep: empty and refused |
| `the_console_passes_the_battery_ram_through` | `Console::load_ram` shows at `$6005`; `save_ram` returns the bytes |
| `mmc1_refuses_other_images` | Another mapper, 16 KB, 40,000 bytes, 384 KB or 1 MB of PRG, 2 KB of CHR ROM; 256 and 512 KB are made |
| `prg_mode_0_puts_r6_at_8000_r7_at_a000_and_fixes_the_last_two` (MMC3) | Bank for each quarter, byte 0 and the last byte of each |
| `prg_mode_1_swaps_8000_and_c000` | R6 at `$C000`, the second-last at `$8000` |
| `prg_numbers_use_six_bits_and_wrap_past_the_rom` | `$C5` is 5; 37 of 32 is 5 |
| `prg_numbers_reach_the_full_six_bits_on_a_512k_rom` | 37 and 63 on 64 banks |
| `bank_data_goes_to_the_register_the_last_select_named` | R6 then R7; repeated `$8001` writes |
| `registers_decode_bit_0_and_bits_13_and_14_only` | `$9FFE` and `$8FFF` act as `$8000` and `$8001` |
| `chr_without_inversion_puts_the_2k_banks_low_and_the_1k_banks_high` | R0-R5 at their windows, the low bit of R1 ignored |
| `chr_inversion_swaps_the_halves` | The same registers at the other halves |
| `chr_ram_is_8k_and_keeps_writes` | CHR RAM |
| `chr_ram_is_banked_in_eight_1k_banks` | R2 = 5 writes a byte that R2 = 1 does not see; 13 wraps to 5 |
| `mapper_74_puts_ram_in_chr_banks_8_and_9` | Banks 8 and 9 hold what is written, bank 9 seen from another window is the same page, banks 7 and 10 are ROM and lose a write |
| `mapper_191_puts_ram_where_the_bank_number_has_bit_7` | `$80` and `$81` are two pages, `$FF` is the second and `$82` the first, `$7F` is ROM |
| `only_mapper_4_has_all_its_chr_as_rom_and_the_clones_need_their_sizes` | Mapper 4's bank 8 is ROM; 74 and 191 refuse CHR RAM, and 191 refuses 64 and 256 banks of 1 KB |
| `a000_sets_the_mirroring_unless_the_board_is_four_screen` | 0 horizontal, 1 vertical; four-screen stays |
| `prg_ram_has_an_enable_and_a_write_protect_bit` | `$A001`: write protect, disable (open bus), re-enable |
| `a_board_with_a_battery_saves_and_loads_its_ram` | `save_ram`/`load_ram` with and without the flag |
| `a_latch_of_n_gives_an_irq_on_the_n_plus_1_th_clock` | Latches 1, 2, 5 and 255 |
| `the_counter_reloads_after_zero_and_the_irq_repeats_each_period_once_acknowledged` | A second period after `$E000` and `$E001` |
| `a_latch_of_0_gives_an_irq_at_every_clock` | The "new" behavior |
| `the_irq_stays_asserted_until_e000_and_only_e000_clears_it` | `$E001` and `$C001` do not; disabled after `$E000` |
| `a_counter_that_hits_zero_while_disabled_raises_nothing_but_keeps_counting` | Then enabled: the next period |
| `c001_clears_the_counter_so_the_next_clock_reloads_the_latch` | 5 clocks after `$C001` with latch 4 |
| `c000_does_not_touch_the_counter_until_the_next_reload` | The latch changes, the count goes on |
| `a_rise_needs_a12_to_have_been_low_for_9_dots` | 8 dots low gives no clock, 9 does |
| `a_rise_dated_before_its_fall_is_not_a_clock` | A rise with a dot count behind the fall (as a corrupt state could give) does not clock |
| `with_the_old_irq_a_latch_of_0_gives_one_irq_after_a_c001_reload` | Submapper 4: none from a counter already 0, one from the `$C001` reload, then none |
| `with_the_old_irq_a_latch_of_n_still_gives_an_irq_on_the_n_plus_1_th_clock` | Submapper 4 with latch 1, 2, 5, 255 |
| `with_the_new_irq_the_same_sequence_gives_an_irq_every_clock` | The same `$C001` sequence on submapper 0 |
| `a12_staying_high_or_low_does_not_clock_and_only_rises_do` | Only the rise counts |
| `the_counter_sees_pattern_addresses_and_nametable_addresses_alike` | A nametable address is A12 low |
| `rendering_with_sprites_at_1000_clocks_once_a_line_near_dot_260` | Console and PPU: latch 5 gives the IRQ on line 5 near dot 260 |
| `the_irq_reaches_the_cpu_through_the_console` | The CPU's IRQ line follows the board, a cycle late |
| `a_2006_write_that_raises_a12_clocks_the_counter` | The address `$1000` put on the bus by `$2006` |
| `mmc3_refuses_other_images` | Another mapper, 8 KB of PRG; CHR RAM accepted |
| `unsupported_boards_are_refused` | Another mapper, a PRG or CHR size NROM never had |
| `an_accepted_image_of_any_size_stays_in_bounds_for_any_register_values` | Every board over PRG and CHR sizes in exact bytes (not only what iNES 1.0 makes), random register writes, reads and writes on both buses; only a sanitizer build can fail it |
| `the_board_table_names_every_board_and_only_those` | 16 numbers have a name (0, 1, 2, 3, 4, 7, 11, 34, 66, 71, 74, 79, 140, 148, 180, 191), 5 and 255 none; the list reads "0, 1, 2, 3, 4, 7, 11, 34, 66, 71, 74, 79, 140, 148, 180 and 191" |
| `state_io_gives_back_what_it_was_given` | Integers of three widths, bools and an array written and read back; little-endian bytes |
| `a_channel_level_past_what_the_mixer_tables_hold_is_refused` | The pulse, noise and DMC levels and the envelope's decay load below 16 (128 for the DMC) and are refused at it and above |
| `a_reader_fails_when_short_or_when_a_value_is_out_of_range` | Too few bytes, leftovers (`done`), a bound, a bool of 2 and an enumeration out of range |
| `a_state_file_is_a_header_and_a_payload_that_must_be_whole` | A flipped bit anywhere in the header or the payload, an extra byte, a missing one, a short file: all refused |
| `a_loaded_state_runs_exactly_as_the_saved_console_did` | A program using the PPU, all five channels and OAM DMA, saved 14,000 cycles into a frame with the top drawn and loaded into a console run elsewhere, runs 3 frames with the same pictures, registers, RAM, channel outputs and bus; and the saving console loaded back does too |
| `a_state_saved_in_the_write_ignore_window_keeps_it` | A state saved a frame after power-on loads into a console past the window and restores the dots left |
| `a_state_saved_during_dma_resumes_exactly` | Saved 100 cycles into an OAM DMA: the next 600 cycles' bus traffic match, then 3 frames |
| `a_state_saved_during_a_dmc_fetch_resumes_exactly` | Saved at each of the first five cycles of a DMC fetch: 3000 cycles of traffic match, in a console run elsewhere and in one at power-on |
| `the_apu_keeps_its_parity_through_a_load` | A `$4017` write after a load takes effect on the cycle it would have |
| `the_next_dot_after_a_load_puts_the_cpus_nmi_line_where_the_pin_is` | A state whose CPU NMI level and PPU pin disagree is put right by the next dot, as `Console` passes the pin on only when it changes |
| `sound_after_a_load_is_the_same_each_time_and_the_rate_is_kept` | Two loads of one state give the same samples, and a frame still gives about 800 at 48 kHz |
| `a_state_saved_twice_in_a_row_is_the_same_bytes` | Saving changes nothing |
| `a_refused_state_leaves_the_console_as_it_was` | Empty, a wrong magic or version, a byte missing or added, a flipped payload bit: refused, and the console saves as before |
| `a_state_of_another_region_is_refused_and_undone` | A PAL state into an NTSC console and the reverse fail and leave it as it was; each loads into its own region |
| `a_state_of_another_cartridge_is_refused_and_undone` | A state of a console whose PRG differs by one byte is read into everything but the board, refused there, and the console put back |
| `every_board_gives_back_its_registers_and_ram` | For NROM, MMC1, UxROM, CNROM, MMC3, AxROM, GxROM and the SA-008-A: registers, PRG RAM and CHR RAM set one way, saved, set another way, loaded: the same bytes and the same view of the board (including MMC1's half-made register and one-cycle write rule, and MMC3's A12 filter and counter) |
| `mmc1_refuses_register_values_it_cannot_hold` | A state with a shift register of 0 or above `$1F`, a register above `$1F`, or a last write after now is refused; `$1F` and the cycle just written load |
| `the_clones_chr_ram_comes_back` | A byte of the CHR RAM of mappers 74 and 191 through a save and a load |
| `the_prg_ram_comes_back` | A byte of MMC1's PRG RAM |
| `the_ppu_latch_decays_on_schedule_after_a_load` | The latch's bits keep the dot they were set at: half a life after a refresh they still read `$FF` after a load |
| `the_data_bus_and_the_controllers_come_back` | The data bus, a half-read shift register, and a strobe held high |
| `an_irq_in_flight_when_saved_arrives_on_time` | Saved on the cycle the frame IRQ is raised: the next 40 cycles' traffic match |
| `a_state_of_another_board_is_refused` | A UxROM state into an AxROM console |
| `an_observer_is_told_of_every_cycle_with_the_beam_where_it_ended` | One `CycleEvent` per tick, with the tick's address and result and the PPU's scanline and dot after it |
| `the_cpus_accesses_are_the_ticks_bus_cycles_in_order` | 300 cycles of loads, stores and a read-modify-write: one access a cycle, equal to the tick's address, data, direction and kind, reset included |
| `an_oam_dma_reports_its_own_reads_and_writes_and_the_held_cpu_reports_none` | 256 reads from `$0200` up and 256 writes to `$2004`, all `oam_dma`, the first byte `$A5`; the CPU's held reads are not there |
| `a_dmc_fetch_is_attributed_to_the_dmc` | The first `dmc_dma` access is a data read of `$C000` |
| `a_breakpoint_stops_the_console_before_its_instruction_runs` | Stopped at `$8003` with X 1 and `$0300` still 0, registers settable; a stopped console runs nothing; after `resume` the next pass hits again with X 2 and `$0300` 1 |
| `a_breakpoint_on_the_reset_vector_stops_before_the_first_instruction` | Stopped at `$8000` after exactly 7 cycles |
| `a_breakpoint_on_an_nmi_handler_stops_on_entering_it` | Stopped at `$9000` with the handler's `INX` not run |
| `breakpoints_can_be_removed_and_the_frame_then_runs_to_its_end` | A second add changes nothing; removing an absent address changes nothing; with none the frame completes |
| `a_write_watch_stops_at_the_cycle_of_the_write_even_in_the_middle_of_an_instruction` | `INC $0300` hits first on the dummy write of the old value (registers not settable), then on the new one |
| `a_read_watch_ignores_writes_and_a_write_watch_ignores_reads` | A read-only loop under a write watch and a write-only loop under a read watch run a whole frame; the access watch stops |
| `a_watch_covers_a_range_and_sees_register_reads_and_oam_dma_writes` | A read of `$2002` under `$2000`-`$2007`; the DMA's write of `$A5` to `$2004`, as `oam_dma` |
| `watchpoints_can_be_removed` | A watch of another kind is not it; removing the right one lets the frame run |
| `the_trace_is_called_each_cycle_and_the_first_stop_is_the_one_kept` | The trace count equals the cycles run; a breakpoint then a watchpoint stop in turn; an empty trace stops the calls |
| `a_second_hit_before_a_resume_does_not_replace_the_first_stop` | A watchpoint hit and a breakpoint reached by `step_instruction` after a stop leave `stop()` as it was |
| `a_debugger_lets_go_of_the_console_when_it_goes` | The observer is null again after the destructor, and a frame then runs |
| `a_debugger_that_never_hits_changes_nothing_about_the_machine` | Two consoles over 100,000 cycles of counting, OAM DMA and rendering, one with a debugger (a breakpoint, a watch and a trace that never hit): every tick and every dot equal |
| `the_ines_parser_agrees_with_an_oracle_on_random_files` | Random headers and bodies, short, exact or one byte off: the error returned is the one an independent rule gives, a refusal leaves the output as it was, and an accepted file's sizes, flags, mapper and bytes match |
| `a_board_made_from_a_random_image_survives_random_accesses` | Every board on random images of odd sizes, 3,000 random CPU and PPU accesses, cycles and RAM loads each, then its state saves and loads back whole |
| `a_state_with_damaged_fields_and_a_good_crc_is_refused_or_safe` | One or two bytes of a real state, outside the picture, set to an extreme and the CRC made again, on ten boards: a refusal leaves the console as it was; an accepted state runs and saves and loads back the same bytes |
