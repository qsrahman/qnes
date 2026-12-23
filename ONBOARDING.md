# Onboarding

A walk through the code as it exists. It changes with the code; what is planned is in `PLAN.md`.

## Files

| File | What it holds |
|---|---|
| `include/qnes.h`, `src/qnes.c` | The library's version string and `qnes_cpu_init` |
| `include/qnes_ines.h`, `src/ines.c` | The iNES loader |
| `tests/test_main.c` | The test program's `main`, and the CPU and version tests |
| `tests/test_ines.c` | The loader's tests |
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
| `test_truncated_images_are_rejected` | A file one byte short of its CHR, of its PRG, header only, and short once the trainer counts |
