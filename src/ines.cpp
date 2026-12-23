/* The header layout is the one on https://www.nesdev.org/wiki/INES. */
#include <ines.h>

#include <utility>

namespace qnes {

namespace {

constexpr std::size_t header_size = 16;
constexpr std::size_t trainer_size = 512;
constexpr std::size_t prg_unit = 16384;
constexpr std::size_t chr_unit = 8192;

constexpr unsigned flags6_vertical = 0x01;
constexpr unsigned flags6_battery = 0x02;
constexpr unsigned flags6_trainer = 0x04;
constexpr unsigned flags6_four_screen = 0x08;
constexpr unsigned flags7_format_mask = 0x0C;
constexpr unsigned flags7_nes2 = 0x08;

}  // namespace

InesError parse_ines(const std::vector<std::uint8_t>& data, Cartridge& out) {
    if (data.size() < header_size) {
        return InesError::too_short;
    }
    if (data[0] != 'N' || data[1] != 'E' || data[2] != 'S' || data[3] != 0x1A) {
        return InesError::magic;
    }
    if ((data[7] & flags7_format_mask) == flags7_nes2) {
        return InesError::nes2;
    }
    if (data[4] == 0) {
        return InesError::no_prg;
    }

    const bool has_trainer = (data[6] & flags6_trainer) != 0;
    const std::size_t prg_size = data[4] * prg_unit;
    const std::size_t chr_size = data[5] * chr_unit;
    // The sizes are at most a few megabytes, so the sum cannot wrap.
    if (data.size() - header_size < (has_trainer ? trainer_size : 0) + prg_size + chr_size) {
        return InesError::truncated;
    }

    Cartridge cart;
    auto next = data.begin() + header_size;
    auto take = [&next](std::size_t size) {
        std::vector<std::uint8_t> bytes(next, next + static_cast<std::ptrdiff_t>(size));
        next += static_cast<std::ptrdiff_t>(size);
        return bytes;
    };
    if (has_trainer) {
        cart.trainer = take(trainer_size);
    }
    cart.prg = take(prg_size);
    cart.chr = take(chr_size);
    cart.chr_ram = data[5] == 0;

    /* Old tools wrote text such as "DiskDude!" over bytes 7 to 15, which would corrupt the upper
     * mapper nibble, so it counts only when bytes 12 to 15 are clean. */
    const bool clean = (data[12] | data[13] | data[14] | data[15]) == 0;
    const unsigned mapper_high = clean ? (data[7] & 0xF0U) : 0U;
    cart.mapper = static_cast<std::uint8_t>((data[6] >> 4) | mapper_high);
    cart.battery = (data[6] & flags6_battery) != 0;
    if (data[6] & flags6_four_screen) {
        cart.mirroring = Mirroring::four_screen;
    } else {
        cart.mirroring = (data[6] & flags6_vertical) ? Mirroring::vertical : Mirroring::horizontal;
    }
    out = std::move(cart);
    return InesError::ok;
}

}  // namespace qnes
