#ifndef BOARD_H
#define BOARD_H

#include <ines.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

/* What the boards share: the sizes and addresses of the cartridge's memory, the CHR that is ROM or
 * RAM, and the battery-backed PRG RAM. For the board sources; nothing outside them needs it. */
namespace qnes::board {

constexpr std::uint16_t prg_ram_start = 0x6000;
constexpr std::uint16_t prg_start = 0x8000;  // the RAM ends where the ROM starts
constexpr std::size_t prg_8k = 8192;
constexpr std::size_t prg_16k = 16384;
constexpr std::size_t prg_32k = 32768;
constexpr std::size_t chr_1k = 1024;
constexpr std::size_t chr_4k = 4096;
constexpr std::size_t chr_8k = 8192;

/* The 8 KB of CHR RAM or of PRG RAM that a board owns. */
using Ram8k = std::array<std::uint8_t, 8192>;

/* The byte of CHR at index, in the board's RAM if the image has no CHR ROM. */
inline std::uint8_t chr_byte(const Cartridge& cart, const Ram8k& ram, std::size_t index) {
    return cart.chr_ram ? ram[index] : cart.chr[index];
}

/* A write to CHR: lands in RAM, and is lost on ROM. */
inline void chr_store(const Cartridge& cart, Ram8k& ram, std::size_t index, std::uint8_t value) {
    if (cart.chr_ram) {
        ram[index] = value;
    }
}

/* Mapper::save_ram and load_ram of a board whose PRG RAM is battery-backed when the header says
 * so: empty, or false and unchanged, for one that is not or for bytes of another size. */
inline std::vector<std::uint8_t> battery_ram(const Cartridge& cart, const Ram8k& ram) {
    if (!cart.battery) {
        return {};
    }
    return std::vector<std::uint8_t>(ram.begin(), ram.end());
}

inline bool load_battery_ram(const Cartridge& cart, Ram8k& ram,
                             const std::vector<std::uint8_t>& bytes) {
    if (!cart.battery || bytes.size() != ram.size()) {
        return false;
    }
    std::copy(bytes.begin(), bytes.end(), ram.begin());
    return true;
}

}  // namespace qnes::board

#endif
