# Onboarding

A walk through the code as it exists. It changes with the code; what is planned is in `PLAN.md`.
Everything is C++17 in `namespace qnes`; only the CPU library (`../mos65xx`) is C.

## Files

| File | What it holds |
|---|---|
| `include/cpu.h` | `Cpu<Bus>`, the C++ wrapper around the C CPU library |
| `include/ppu.h`, `src/ppu.cpp` | `Ppu`, the 2C02's frame timing so far |
| `include/console.h`, `src/console.cpp` | `Console`, the master clock that owns and advances the machine |
| `include/cpu_bus.h`, `src/cpu_bus.cpp` | `CpuBus`, the CPU's memory map |
| `include/qnes.h`, `src/qnes.cpp` | The library's version string and `ricoh_2a03_config` |
| `include/ines.h`, `src/ines.cpp` | The iNES loader and the `Cartridge` it fills |
| `include/mapper.h` | `Mapper`, the interface of a cartridge board |
| `include/nrom.h`, `src/nrom.cpp` | Mapper 0 (NROM) |
| `tests/test_main.cpp` | The test program's `main`, and the version and flat-bus tests |
| `tests/test_cpu.cpp` | The `Cpu` wrapper's tests |
| `tests/test_cpu_bus.cpp` | The memory map's tests |
| `tests/test_console.cpp` | The console clock's tests |
| `tests/test_ppu.cpp` | The PPU's frame timing tests |
| `tests/test_ines.cpp` | The loader's tests |
| `tests/test_mapper.cpp` | NROM's tests, through the `Mapper` interface |
| `tests/nestest.cpp` | The optional nestest runner, its own executable |
| `tests/test_common.h` | The `CHECK` macro, the `board()` helper that builds an NROM board around a program, and the declarations of the tests `main` runs |

`CMakeLists.txt` builds `qnes_core` (a static library, linked to the sibling `m6502` CPU library) and
`qnes_tests`. Both languages are enabled because `m6502` is C and asks every consumer for `c_std_17`.
Nothing else is built yet.

## The CPU

### `Cpu<Bus>` (`include/cpu.h`)

A header-only wrapper around `m6502_t`, the C library's CPU. `Bus` is any type with
`read(address, Access)` and `write(address, value, Access)`, and optionally `peek(address)`; its
presence is detected at compile time (`detail::has_peek`, a `std::void_t` test) and only then is the
C library's peek callback set. The three C callbacks are static member functions that cast the
`void*` context back to the `Bus` and forward, converting the access kind to the `Access` enum class,
whose values are the C library's. The CPU does one bus access per tick through them, so the bus is
where the console's memory map will sit. The callbacks are `noexcept`: a bus that throws ends the
program instead of unwinding through C code. The bus is held by reference.

The member functions mirror the C API one to one: `reset`, `tick` (returns the cycle and the result
as a `Tick`), `step_instruction`, `run`, the four line setters, `registers`, `set_registers`,
`cycle_count`, `jammed`, `snapshot` and `restore`. Errors the caller cannot cause are asserted. The
two it can cause return `false` and change nothing: `set_registers` in the middle of an instruction,
and `restore` of a snapshot that cannot be a CPU's state. Anything else is reachable through `raw()`,
the underlying `m6502_t`.

### `ricoh_2a03_config` (`src/qnes.cpp`)

Returns the CPU library's config with `decimal_disabled` set, which makes it a Ricoh 2A03: ADC and
SBC (and the unofficial RRA, ISC and ARR) work in binary whatever the D flag says. Pass it to the
`Cpu` constructor.

`version` returns the CMake project version, which the build passes in as the `VERSION` macro.

## The loader (`src/ines.cpp`)

### `parse_ines`

Takes the bytes of an iNES file (a `std::vector<std::uint8_t>`) and fills a `Cartridge` with the
mapper number, the mirroring, the battery flag, and copies of the trainer, PRG ROM and CHR ROM. The
cartridge owns its bytes, so the file's buffer can be dropped. It does no file I/O.

It checks, in this order: that there are 16 bytes, the `NES` + `$1A` magic, that the header is not
NES 2.0 (flag bits `$0C` of byte 7 equal to `$08`; not supported yet), that PRG size is not zero,
and that the file is long enough for the trainer, PRG and CHR the header declares. Bytes after the CHR
ROM are ignored. The output is written only on success, by moving a finished `Cartridge` into it.

Two header details are easy to miss. A CHR size of 0 means the board has CHR RAM: `chr_ram` is set and
`chr` is empty. The upper mapper nibble comes from byte 7 only when bytes 12 to 15 are zero, because
old tools wrote text such as "DiskDude!" there. The four-screen flag overrides the vertical bit.

### `CpuBus` (`src/cpu_bus.cpp`)

The CPU's memory map, written as the `Bus` of a `Cpu<CpuBus>`. It owns the 2 KB of RAM and a byte for
the data bus, and refers to the cartridge's `Mapper`. `read` and `write` choose by address:

| Address | Read | Write |
|---|---|---|
| `$0000`-`$1FFF` | RAM at `address & $7FF` | RAM at `address & $7FF` |
| `$2000`-`$3FFF` | PPU registers: a placeholder, so open bus | ignored |
| `$4000`-`$401F` | APU and I/O: a placeholder, so open bus | ignored |
| `$4020`-`$FFFF` | `Mapper::cpu_read`, or open bus if it answers nothing | `Mapper::cpu_write` |

Open bus is one byte, `data_bus_`: a read that something drives loads it with the value, and a read
of nothing returns it unchanged. A write loads it with the written value too, wherever it goes. (The
wiki's open bus page does not say that for writes; the CPU does drive the bus then, so it is
modeled, and the blargg tests will tell.) This is also why `LDA $5000` reads `$50`: the operand
fetch of the address's high byte was the last access. The PPU's own registers return the PPU's I/O
bus, not the CPU's, which step 3 will do; the placeholders return the CPU's latch until then. RAM
starts as zero, though the real RAM's contents are undefined. The access kind is ignored, so dummy
reads reach the bus as they should. There is no `peek` yet.

### `Ppu` (`src/ppu.cpp`)

So far only the frame's timing: `tick` runs one dot and moves the beam, which is a `scanline` (0 to
261) and a `dot` (0 to 340), numbered as on the wiki. Lines 0-239 are visible, 240 is idle, 241-260
are vblank and 261 is the pre-render line. The `vblank` flag is set by the tick that reaches line
241, dot 1 and cleared by the one that reaches line 261, dot 1, 6820 dots later.

The odd-frame skip: when the frame the beam is about to enter is odd and rendering is on, the tick at
line 261, dot 339 lands on line 0, dot 0, so dot 340 of the pre-render line is never run and the
frame is 89,341 dots instead of 89,342. The switch is read at that tick, as the wiki says it must
be on. `set_rendering_enabled` stands in for the mask register until step 3.2. The initial position
(line 0, dot 0) and an even first frame are provisional; the wiki does not state them (see the open
decisions in `PLAN.md`).

### `Console` (`src/console.cpp`)

The machine so far: it owns the cartridge (a `Mapper` it is given), the `CpuBus` that refers to it, and
the `Cpu<CpuBus>` that refers to the bus, declared in that order so that they are built in that order.
It cannot be copied. `tick` is one CPU cycle: it runs the CPU's tick, then adds three to `ppu_dots`
(NTSC: the master clock divided by 12 for the CPU and by 4 for the PPU). `step_instruction` ticks
until the CPU reports the end of an instruction, an interrupt entry or the reset, and returns that
result. `reset` schedules a CPU reset only; the clock goes on, as the reset button does not stop
the PPU. It also owns the `Ppu` and runs three of its dots after each CPU cycle; `ppu_dots` is the PPU's own
count.

The order inside `tick` is a provisional choice: the CPU's access first, then the three dots. Where in
the cycle the CPU really samples the PPU is not documented, so the choice is kept in this one
function, to be settled with the PPU timing test ROMs (see `PLAN.md`).

## Mappers

### `Mapper`

The cartridge board as the console sees it: `cpu_read` and `cpu_write` on the CPU side (`$4020` to
`$FFFF`), `ppu_read` and `ppu_write` on the PPU side (the pattern tables, `$0000` to `$1FFF`), and
`mirroring`, the nametable arrangement right now. `cpu_read` returns a `std::optional`: empty means
the board puts nothing on the bus at that address, so the console can supply the open-bus value
itself. Mappers are not copyable.

### `Nrom`

`Nrom::create` takes a `Cartridge` by value and returns a `std::unique_ptr<Nrom>`, or null if it is
not mapper 0, its PRG is not 16 or 32 KB, or its CHR ROM is not 8 KB. (The constructor is private so
that no half-checked board exists; `create` therefore uses `new`, which `make_unique` cannot.) PRG at
`$8000` and up is read with `(address - $8000) & (size - 1)`: for 32 KB that is the identity, and for
16 KB it repeats the bank in the upper half, so the vectors at `$FFFA` are the end of the one bank.
Below `$8000` the board drives nothing (the standard NROM has no PRG RAM). CHR ROM is read from the
cartridge and ignores writes; with no CHR ROM the board has 8 KB of RAM in a `std::array`, zero at
start. Mirroring is whatever the header said.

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

## Tests

Each test is a function returning `bool`; `CHECK` prints the failing line and returns `false`.

| Name | What it checks |
|---|---|
| `the_library_reports_the_project_version` | `version` equals the CMake project version |
| `the_cpu_library_is_linked` | `m6502_get_opcode_info` answers for NOP |
| `the_cpu_runs_a_program_on_a_flat_bus` | A small program on 64 KB of RAM: registers, status, result and the 20-tick cycle count |
| `the_2a03_ignores_decimal_mode` | The same program on a default CPU ends with the BCD result, so the option matters |
| `the_bus_sees_each_access_with_its_kind` | The reset sequence's kinds, then opcode and operand fetches, and a write with its address and value |
| `tick_step_and_run_count_cycles` | `step_instruction` takes 2 cycles for CLC, `run(10)` runs exactly 10, and the count follows |
| `registers_can_be_set_only_between_instructions` | `set_registers` works at a boundary and returns false, changing nothing, after a fetch |
| `a_snapshot_restores_the_same_run` | A mid-instruction snapshot, restored, gives the same registers and count; an impossible one is refused |
| `the_input_lines_reach_the_cpu` | IRQ with I clear enters the handler; RDY low repeats a read and holds the program counter |
| `a_bus_without_peek_still_works` | The disassembler refuses with no peek |
| `peek_reaches_the_disassembler_and_causes_no_access` | `LDA #$42` is disassembled through peek and the bus sees no access |
| `ram_is_repeated_every_800` | RAM at `$0000`, `$0800`, `$1000` and `$1800` is one RAM, and neighbours stay apart |
| `the_map_has_its_boundaries_where_it_should` | Which of 17 addresses around each boundary hold a value, by writing, reading elsewhere and reading back |
| `unmapped_reads_return_the_last_value_on_the_bus` | Open-bus reads return and keep the latch; driven reads replace it |
| `a_write_puts_its_value_on_the_bus_wherever_it_goes` | A write loads the latch, and writes to the placeholders and ROM change no memory |
| `the_cartridge_answers_from_4020_up` | PRG reads, the 16 KB repeat and the vectors, through the bus |
| `the_cartridge_gets_exactly_the_space_from_4020` | With a test mapper that answers everywhere: `$401F` is not the cartridge's and `$4020` is; writes reach it only from `$4020` |
| `the_cpu_sees_the_map_through_its_accesses` | A program on the CPU: a store through a RAM mirror, a load back, and `LDX $5000` reading the high address byte |
| `every_cpu_cycle_brings_three_dots` | After each of 500 ticks, the cycle number is `i` and the dots are `3 * i` |
| `a_known_program_is_counted_instruction_by_instruction` | Reset is 7 cycles and 21 dots (the nestest log's first line); then LDA, STA and JMP end at 9, 13 and 16 cycles |
| `a_later_reset_does_not_restart_the_clock` | A second reset adds its 7 cycles and 21 dots to the running totals |
| `starts_at_the_top_left_with_vblank_clear` | Power-on position and the first tick |
| `a_line_is_341_dots_and_a_frame_262_lines` | The wrap at dot 340 and line 261, and 89,342 dots per frame |
| `vblank_rises_at_241_1_and_falls_at_261_1` | The dot of each vblank event over two frames, 6820 dots apart, one frame between repeats |
| `without_rendering_no_frame_is_short` | Five frames, each 89,342 dots, with rendering off |
| `with_rendering_every_other_frame_is_one_dot_short` | The 89,341 and 89,342 alternation, and (339,261) followed by (0,0) |
| `the_skip_follows_the_rendering_switch_at_the_last_moment` | Switching on before dot 339 skips; after it, no |
| `a_plain_image_is_located` | Mapper, mirroring, and that `prg` and `chr` hold the right bytes |
| `no_chr_rom_means_chr_ram` | CHR size 0 gives `chr_ram` and an empty `chr` |
| `battery_trainer_and_four_screen_flags` | The battery and trainer flags, the trainer bytes, and four-screen over vertical |
| `the_mapper_comes_from_both_flag_bytes` | The two nibbles, and the junk-bytes rule |
| `extra_bytes_after_the_chr_rom_are_ignored` | Trailing bytes do not matter |
| `bad_images_are_rejected` | Short files, bad magic, NES 2.0 and no PRG, each leaving the output untouched |
| `truncated_images_are_rejected` | A file one byte short of its CHR, of its PRG, header only, and short once the trainer counts |
| `prg_32k_is_mapped_straight` | `$8000` and `$FFFF` read the first and last PRG byte, `$C000` the middle one |
| `prg_16k_repeats_in_the_upper_half` | `$8000 + n` and `$C000 + n` read the same byte, vectors included |
| `below_the_prg_the_board_drives_nothing` | `$4020` to `$7FFF` read as empty |
| `writes_to_the_prg_rom_change_nothing` | Writes to PRG leave reads unchanged, and a write below it does not make the board answer |
| `chr_rom_reads_and_ignores_writes` | CHR ROM bytes, and that a PPU write does not change them |
| `chr_ram_is_written_and_read_back` | CHR RAM starts at zero, keeps what is written, and is per board |
| `mirroring_is_the_headers` | The arrangement comes from the cartridge |
| `unsupported_boards_are_refused` | Another mapper, a PRG or CHR size NROM never had |
