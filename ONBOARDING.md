# Onboarding

A walk through the code as it exists. It changes with the code; what is planned is in `PLAN.md`.

## Files

| File | What it holds |
|---|---|
| `include/qnes.h`, `src/qnes.c` | The library's version string and `qnes_cpu_init` |
| `include/qnes_ines.h`, `src/ines.c` | The iNES loader |
| `include/qnes_mapper.h`, `src/mapper.c`, `src/nrom.c` | The mapper interface, and mapper 0 (NROM) |
| `tests/test_main.c` | The test program's `main`, and the CPU and version tests |
| `tests/test_ines.c` | The loader's tests |
| `tests/test_mapper.c` | NROM's tests, through the mapper interface |
| `tests/test_common.h` | The `CHECK` macro and the declarations of the tests `main` runs |

`CMakeLists.txt` builds `qnes_core` (a static library, linked to the sibling `m6502` CPU library) and
`qnes_tests`. Nothing else is built yet.

## The CPU (`src/qnes.c`)

### `qnes_cpu_init`

Calls `m6502_init` with `decimal_disabled` set, which makes the CPU a Ricoh 2A03: ADC and SBC (and
the unofficial RRA, ISC and ARR) work in binary whatever the D flag says. The bus is passed through
untouched. The CPU does one bus access per `m6502_tick`, through the bus's read and write
callbacks, and the callback is where the console's memory map will sit.

## The loader (`src/ines.c`)

### `qnes_ines_parse`

Takes the bytes of an iNES file and fills a `qnes_cartridge_t` with the mapper number, the mirroring,
the battery flag, and pointers to the trainer, PRG ROM and CHR ROM inside those same bytes. It does no
file I/O and no allocation, so the caller keeps the bytes alive.

It checks, in this order: the arguments, that there are 16 bytes, the `NES` + `$1A` magic, that the
header is not NES 2.0 (flag bits `$0C` of byte 7 equal to `$08`; not supported yet), and that PRG size
is not zero. Then it computes where each part starts (trainer, if flag 2 of byte 6 is set, then PRG,
then CHR) and rejects a file too short for all of them. The subtractions compare the remaining size,
so no sum can wrap. Bytes after the CHR ROM are ignored. The output is written only on success.

Two header details are easy to miss. A CHR size of 0 means the board has CHR RAM: `chr_ram` is set and
`chr` is null. The upper mapper nibble comes from byte 7 only when bytes 12 to 15 are zero, because old
tools wrote text such as "DiskDude!" there. The four-screen flag overrides the vertical bit.

## Mappers (`src/mapper.c`, `src/nrom.c`)

### The interface

A mapper is the cartridge board as the console sees it, a `qnes_mapper_ops_t` of five functions: read
and write on the CPU side (`$4020` to `$FFFF`), read and write on the PPU side (the pattern tables,
`$0000` to `$1FFF`), and the nametable arrangement right now. The CPU read returns `false` when the
board puts nothing on the bus at that address, so that the console can supply the open-bus value
itself. A mapper is the first member of its own state struct, so the `qnes_mapper_t*` the functions
receive casts back to it. The `qnes_mapper_*` functions in `mapper.c` just call through the table.

### NROM

`qnes_nrom_init` takes a `qnes_cartridge_t` and refuses anything that is not mapper 0, a PRG that is
not 16 or 32 KB, or a CHR ROM that is not 8 KB. PRG at `$8000` and up is read with
`(address - $8000) & (size - 1)`: for 32 KB that is the identity, and for 16 KB it repeats the bank in
the upper half, so the vectors at `$FFFA` are the end of the one bank. Below `$8000` the board drives
nothing (the standard NROM has no PRG RAM). CHR ROM is read from the cartridge's bytes and ignores
writes; with no CHR ROM the board has 8 KB of RAM inside the struct, zero at start. Mirroring is
whatever the header said.

## Tests

| Name | What it checks |
|---|---|
| `CHECK` | Macro: print the failing line and return 0 |
| `test_the_library_reports_the_project_version` | `qnes_version` equals the CMake project version |
| `test_the_cpu_library_is_linked` | `m6502_get_opcode_info` answers for NOP |
| `test_the_cpu_runs_a_program_on_a_flat_bus` | A small program on 64 KB of RAM: registers, status, result and the 20-tick cycle count |
| `test_the_2a03_ignores_decimal_mode` | The same program on a default CPU ends with the BCD result, so the option matters |
| `test_a_plain_image_is_located` | Mapper, mirroring, and that `prg` and `chr` point at the right bytes |
| `test_no_chr_rom_means_chr_ram` | CHR size 0 gives `chr_ram` and a null `chr` |
| `test_battery_trainer_and_four_screen_flags` | The battery and trainer flags, the trainer pointer, and four-screen over vertical |
| `test_the_mapper_comes_from_both_flag_bytes` | The two nibbles, and the junk-bytes rule |
| `test_extra_bytes_after_the_chr_rom_are_ignored` | Trailing bytes do not matter |
| `test_bad_images_are_rejected` | Null arguments, short files, bad magic, NES 2.0 and no PRG, each leaving the output untouched |
| `test_32k_prg_is_mapped_straight` | `$8000` and `$FFFF` read the first and last PRG byte, `$C000` the middle one |
| `test_16k_prg_repeats_in_the_upper_half` | `$8000 + n` and `$C000 + n` read the same byte, vectors included |
| `test_below_the_prg_the_board_drives_nothing` | `$4020` to `$7FFF` report an open-bus read and leave the value alone |
| `test_writes_to_the_prg_rom_change_nothing` | Writes to PRG leave reads unchanged, and a write below it does not make the board answer |
| `test_chr_rom_reads_and_ignores_writes` | CHR ROM bytes, and that a PPU write does not change them |
| `test_chr_ram_is_written_and_read_back` | CHR RAM starts at zero, keeps what is written, and is per board |
| `test_mirroring_is_the_headers` | The arrangement comes from the cartridge |
| `test_unsupported_boards_are_refused` | Null arguments, another mapper, a PRG or CHR size NROM never had |
| `test_truncated_images_are_rejected` | A file one byte short of its CHR, of its PRG, header only, and short once the trainer counts |
