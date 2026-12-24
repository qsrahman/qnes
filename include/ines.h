#ifndef INES_H
#define INES_H

#include <cstdint>
#include <vector>

namespace qnes {

enum class InesError {
    ok,
    too_short,  // There is no whole 16-byte header.
    magic,      // The header does not start with "NES" and $1A.
    no_prg,     // The header declares no PRG ROM.
    truncated   // The file is shorter than its header says.
};

enum class Mirroring {
    horizontal,   // $2000 and $2400 are one table, $2800 and $2C00 the other.
    vertical,     // $2000 and $2800 are one table, $2400 and $2C00 the other.
    four_screen,  // The cartridge supplies all four tables.
    single_low,   // All four are the first of the console's two tables (CIRAM A).
    single_high   // All four are the second (CIRAM B). A mapper sets these; no header can.
};

/* What an iNES or NES 2.0 image holds. It owns copies of its bytes, so the buffer can go. */
struct Cartridge {
    std::uint16_t mapper = 0;  // The mapper number: 0 to 255 in iNES, to 4095 in NES 2.0.
    std::uint8_t submapper = 0;  // NES 2.0 only, else 0. No board reads it yet.
    Mirroring mirroring = Mirroring::horizontal;  // The header's; a mapper may override it.
    bool battery = false;     // Battery-backed PRG RAM at $6000 to $7FFF.
    bool chr_ram = false;     // No CHR ROM: the board has CHR RAM, and chr is empty.
    std::vector<std::uint8_t> trainer;  // 512 bytes for $7000, or empty.
    std::vector<std::uint8_t> prg;      // PRG ROM, a multiple of 16 KB.
    std::vector<std::uint8_t> chr;      // CHR ROM, a multiple of 8 KB, or empty with chr_ram.
};

/*
 * Reads an iNES or NES 2.0 file held in memory and copies its parts into out. On any error out is
 * left as it was. Bytes after the CHR ROM, such as PlayChoice data, are ignored. Of an NES 2.0
 * header it reads the mapper, submapper and ROM sizes, not the RAM sizes, timing or console type.
 */
[[nodiscard]] InesError parse_ines(const std::vector<std::uint8_t>& data, Cartridge& out);

}  // namespace qnes

#endif
