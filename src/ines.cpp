/* The header layouts are the ones on https://www.nesdev.org/wiki/INES and /wiki/NES_2.0. */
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

/* An NES 2.0 ROM size: a count of units, or, when the high nibble is $F, 2^E * (2M + 1) bytes from
 * the low byte's EEEEEEMM. An exponent of 40 or more gives a size no file can hold. */
/* An NES 2.0 RAM size from its nibble: none for 0, else 64 << n bytes (8 KB for 7). */
std::uint32_t nes2_ram_size(unsigned shift) {
    return shift == 0 ? 0U : std::uint32_t{64} << shift;
}

std::uint64_t nes2_size(unsigned low, unsigned high_nibble, std::uint64_t unit) {
    if (high_nibble != 0x0F) {
        return ((static_cast<std::uint64_t>(high_nibble) << 8) | low) * unit;
    }
    const unsigned exponent = low >> 2;
    return exponent >= 40 ? std::uint64_t{1} << 40
                          : (std::uint64_t{1} << exponent) * ((low & 3U) * 2 + 1);
}

}  // namespace

InesError parse_ines(const std::vector<std::uint8_t>& data, Cartridge& out) {
    if (data.size() < header_size) {
        return InesError::too_short;
    }
    if (data[0] != 'N' || data[1] != 'E' || data[2] != 'S' || data[3] != 0x1A) {
        return InesError::magic;
    }
    const bool nes2 = (data[7] & flags7_format_mask) == flags7_nes2;
    const bool has_trainer = (data[6] & flags6_trainer) != 0;
    // At most 2^40 each, so the sum cannot wrap.
    const std::uint64_t prg_size =
        nes2 ? nes2_size(data[4], data[9] & 0x0FU, prg_unit) : data[4] * prg_unit;
    const std::uint64_t chr_size =
        nes2 ? nes2_size(data[5], data[9] >> 4, chr_unit) : data[5] * chr_unit;
    if (prg_size == 0) {
        return InesError::no_prg;
    }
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
    cart.prg = take(static_cast<std::size_t>(prg_size));
    cart.chr = take(static_cast<std::size_t>(chr_size));
    cart.chr_ram = chr_size == 0;

    if (nes2) {
        cart.mapper = static_cast<std::uint16_t>((data[6] >> 4) | (data[7] & 0xF0U) |
                                                 ((data[8] & 0x0FU) << 8));
        cart.submapper = static_cast<std::uint8_t>(data[8] >> 4);
        cart.timing = static_cast<Timing>(data[12] & 3U);
        cart.prg_ram_size = nes2_ram_size(data[10] & 0x0FU);
        cart.prg_nvram_size = nes2_ram_size(data[10] >> 4);
        cart.chr_ram_size = nes2_ram_size(data[11] & 0x0FU);
        cart.chr_nvram_size = nes2_ram_size(data[11] >> 4);
    } else {
        /* Old tools wrote text such as "DiskDude!" over bytes 7 to 15, which would corrupt the
         * upper mapper nibble, so it counts only when bytes 12 to 15 are clean. */
        const bool clean = (data[12] | data[13] | data[14] | data[15]) == 0;
        const unsigned mapper_high = clean ? (data[7] & 0xF0U) : 0U;
        cart.mapper = static_cast<std::uint16_t>((data[6] >> 4) | mapper_high);
    }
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
