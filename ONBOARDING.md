# Onboarding

A walk through the code as it exists. It changes with the code; what is planned is in `PLAN.md`.
Everything is C++17 in `namespace qnes`; only the CPU library (`../mos65xx`) is C.

## Files

| File | What it holds |
|---|---|
| `include/qnes.h`, `src/qnes.cpp` | The library's version string and `cpu_init` |
| `include/ines.h`, `src/ines.cpp` | The iNES loader and the `Cartridge` it fills |
| `include/mapper.h` | `Mapper`, the interface of a cartridge board |
| `include/nrom.h`, `src/nrom.cpp` | Mapper 0 (NROM) |
| `tests/test_main.cpp` | The test program's `main`, and the CPU and version tests |
| `tests/test_ines.cpp` | The loader's tests |
| `tests/test_mapper.cpp` | NROM's tests, through the `Mapper` interface |
| `tests/test_common.h` | The `CHECK` macro and the declarations of the tests `main` runs |

`CMakeLists.txt` builds `qnes_core` (a static library, linked to the sibling `m6502` CPU library) and
`qnes_tests`. Both languages are enabled because `m6502` is C and asks every consumer for `c_std_17`.
Nothing else is built yet.

## The CPU (`src/qnes.cpp`)

### `cpu_init`

Calls `m6502_init` with `decimal_disabled` set, which makes the CPU a Ricoh 2A03: ADC and SBC (and
the unofficial RRA, ISC and ARR) work in binary whatever the D flag says. The bus is passed through
untouched. The CPU does one bus access per `m6502_tick`, through the bus's read and write
callbacks, and the callback is where the console's memory map will sit.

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

## Tests

Each test is a function returning `bool`; `CHECK` prints the failing line and returns `false`.

| Name | What it checks |
|---|---|
| `the_library_reports_the_project_version` | `version` equals the CMake project version |
| `the_cpu_library_is_linked` | `m6502_get_opcode_info` answers for NOP |
| `the_cpu_runs_a_program_on_a_flat_bus` | A small program on 64 KB of RAM: registers, status, result and the 20-tick cycle count |
| `the_2a03_ignores_decimal_mode` | The same program on a default CPU ends with the BCD result, so the option matters |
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
