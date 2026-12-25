/* Mapper 1: https://www.nesdev.org/wiki/MMC1 */
#include <mmc1.h>
#include <state.h>

namespace qnes {

using namespace board;

namespace {

constexpr std::size_t prg_256k = 262144;
constexpr std::size_t prg_512k = 524288;

/* The PRG RAM the NES 2.0 header says, volatile and battery-backed together (none from an iNES
 * header). */
std::size_t header_ram(const Cartridge& cart) {
    return std::size_t{cart.prg_ram_size} + cart.prg_nvram_size;
}

}  // namespace

Mmc1::Mmc1(Cartridge cart) : BoardOf(std::move(cart)) {
    const std::size_t ram = header_ram(cart_);

    use_prg_ram(true, ram == 2 * prg_8k || ram == 4 * prg_8k ? ram : prg_8k);
}

/* PRG is 32 to 256 KB in 16 KB steps, or exactly 512 KB: over 256 KB the board is SUROM's two
 * halves, whose fixed bank is outer + 15, which any other size would put past the ROM. CHR is RAM
 * or a multiple of 8 KB. */
bool Mmc1::accepts(const Cartridge& cart) {
    return cart.mapper == 1 && cart.prg.size() >= 2 * prg_16k && cart.prg.size() % prg_16k == 0 &&
           (cart.prg.size() <= prg_256k || cart.prg.size() == prg_512k) &&
           (cart.chr_ram || cart.chr.size() % chr_8k == 0);
}

void Mmc1::update_banks() {
    /* On a 512 KB ROM the outer half is picked by CHR bank 0's bit 4, and applies to the fixed
     * bank too. */
    const bool large = cart_.prg.size() > prg_256k;
    const std::size_t outer = large && (chr0_ & 0x10U) ? 16U : 0U;
    const std::size_t last = large ? outer + 15U : prg_banks(prg_16k) - 1;
    const std::size_t selected = prg_ & 0x0FU;

    switch ((control_ >> 2) & 3U) {
    case 2:
        map_prg(prg_start, prg_16k, outer);
        map_prg(0xC000, prg_16k, outer + selected);
        break;
    case 3:
        map_prg(prg_start, prg_16k, outer + selected);
        map_prg(0xC000, prg_16k, last);
        break;
    default:  // 32 KB: the register's low bit is ignored
        map_prg(prg_start, prg_32k, (outer + selected) / 2);
        break;
    }
    if (control_ & 0x10U) {
        map_chr(0x0000, chr_4k, chr0_);
        map_chr(0x1000, chr_4k, chr1_);
    } else {  // 8 KB: the low bit is ignored and the second half follows the first
        map_chr(0, chr_8k, chr0_ / 2);
    }
    /* The RAM: SNROM's disable bit (unless the bit is the PRG half's), and SOROM's and SXROM's bank
     * number, from CHR bank 0 whatever the CHR mode. */
    const bool snrom = cart_.chr_ram && header_ram(cart_) == prg_8k && !large;
    std::size_t ram_bank = 0;

    if (cart_.chr_ram && prg_ram_.size() == 4 * prg_8k) {
        ram_bank = (chr0_ >> 2) & 3U;
    } else if (cart_.chr_ram && prg_ram_.size() == 2 * prg_8k) {
        ram_bank = (chr0_ >> 3) & 1U;
    }
    prg_ram_on_ = !(snrom && (chr0_ & 0x10U));
    map_prg_ram(ram_bank);
    switch (control_ & 3U) {
    case 0:
        mirroring_ = Mirroring::single_low;
        break;
    case 1:
        mirroring_ = Mirroring::single_high;
        break;
    case 2:
        mirroring_ = Mirroring::vertical;
        break;
    default:
        mirroring_ = Mirroring::horizontal;
        break;
    }
}

void Mmc1::write_register(std::uint16_t address, std::uint8_t value) {
    const bool consecutive = last_write_ == cycle_;

    last_write_ = cycle_ + 1;
    if (value & 0x80U) {
        shift_ = empty_shift;
        control_ |= 0x0C;
        update_banks();
    } else if (!consecutive) {
        load_register(address, value);
    }
}

void Mmc1::load_register(std::uint16_t address, std::uint8_t value) {
    const bool full = shift_ & 1U;

    shift_ = static_cast<std::uint8_t>((shift_ >> 1) | ((value & 1U) << 4));
    if (!full) {
        return;
    }
    switch ((address >> 13) & 3U) {
    case 0:
        control_ = shift_;
        break;
    case 1:
        chr0_ = shift_;
        break;
    case 2:
        chr1_ = shift_;
        break;
    default:
        prg_ = shift_;
        break;
    }
    shift_ = empty_shift;
    update_banks();
}

void Mmc1::board_state(StateIo& io) {
    io.value(chr_ram_);
    state_prg_ram(io);
    io.value(shift_);
    io.require(shift_ >= 1 && shift_ <= 0x1F);  // the marker bit, then the bits so far
    io.bounded(control_, 32);                   // the registers are five bits
    io.bounded(chr0_, 32);
    io.bounded(chr1_, 32);
    io.bounded(prg_, 32);
    io.value(cycle_);
    io.value(last_write_);
    io.require(last_write_ == ~std::uint64_t{0} || last_write_ <= cycle_ + 1);  // not after now
}

}  // namespace qnes
