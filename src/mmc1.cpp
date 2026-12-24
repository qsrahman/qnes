/* Mapper 1: https://www.nesdev.org/wiki/MMC1 */
#include <mmc1.h>
#include <state.h>

#include <algorithm>
#include <utility>

namespace qnes {

namespace {

constexpr std::uint16_t prg_ram_start = 0x6000;
constexpr std::uint16_t prg_start = 0x8000;
constexpr std::size_t prg_16k = 16384;
constexpr std::size_t prg_256k = 262144;
constexpr std::size_t prg_512k = 524288;
constexpr std::size_t chr_4k = 4096;

}  // namespace

std::unique_ptr<Mmc1> Mmc1::create(Cartridge cart) {
    if (cart.mapper != 1 || cart.prg.size() < 2 * prg_16k || cart.prg.size() > prg_512k ||
        (cart.chr_ram ? !cart.chr.empty() : cart.chr.empty())) {
        return nullptr;
    }
    return std::unique_ptr<Mmc1>(new Mmc1(std::move(cart)));
}

Mmc1::Mmc1(Cartridge cart) : cart_(std::move(cart)) {}

std::size_t Mmc1::prg_bank(std::uint16_t address) const {
    const std::size_t banks = cart_.prg.size() / prg_16k;
    /* On a 512 KB ROM the outer half is picked by CHR bank 0's bit 4, and applies to the fixed
     * bank too. */
    const std::size_t outer = cart_.prg.size() > prg_256k && (chr0_ & 0x10U) ? 16U : 0U;
    const std::size_t last = cart_.prg.size() > prg_256k ? outer + 15U : banks - 1;
    const std::size_t selected = prg_ & 0x0FU;
    const bool upper = address >= 0xC000;

    switch ((control_ >> 2) & 3U) {
    case 2:
        return upper ? (outer + selected) % banks : outer;
    case 3:
        return upper ? last : (outer + selected) % banks;
    default:  // 32 KB: the register's low bit is ignored
        return (outer + (selected & 0x0EU) + (upper ? 1U : 0U)) % banks;
    }
}

std::optional<std::uint8_t> Mmc1::cpu_read(std::uint16_t address) {
    if (address < prg_ram_start) {
        return std::nullopt;
    }
    if (address < prg_start) {
        return prg_ram_[address - prg_ram_start];
    }
    return cart_.prg[prg_bank(address) * prg_16k + (address & (prg_16k - 1))];
}

void Mmc1::cpu_write(std::uint16_t address, std::uint8_t value) {
    if (address >= prg_ram_start && address < prg_start) {
        prg_ram_[address - prg_ram_start] = value;
        return;
    }
    if (address < prg_start) {
        return;
    }
    const bool consecutive = last_write_ == cycle_;

    last_write_ = cycle_ + 1;
    if (value & 0x80U) {
        shift_ = empty_shift;
        control_ |= 0x0C;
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
}

std::size_t Mmc1::chr_index(std::uint16_t address) const {
    const std::size_t size = cart_.chr_ram ? chr_ram_.size() : cart_.chr.size();
    const std::size_t banks = size / chr_4k;
    std::size_t bank = 0;

    if (control_ & 0x10U) {
        bank = address < 0x1000 ? chr0_ : chr1_;
    } else {  // 8 KB: the low bit is ignored and the second half follows the first
        bank = (chr0_ & 0x1EU) + (address < 0x1000 ? 0U : 1U);
    }
    return (bank % banks) * chr_4k + (address & (chr_4k - 1));
}

std::uint8_t Mmc1::ppu_read(std::uint16_t address) {
    const std::size_t index = chr_index(address & 0x1FFFU);

    return cart_.chr_ram ? chr_ram_[index] : cart_.chr[index];
}

void Mmc1::ppu_write(std::uint16_t address, std::uint8_t value) {
    if (cart_.chr_ram) {
        chr_ram_[chr_index(address & 0x1FFFU)] = value;
    }
}

std::vector<std::uint8_t> Mmc1::save_ram() const {
    if (!cart_.battery) {
        return {};
    }
    return std::vector<std::uint8_t>(prg_ram_.begin(), prg_ram_.end());
}

bool Mmc1::load_ram(const std::vector<std::uint8_t>& bytes) {
    if (!cart_.battery || bytes.size() != prg_ram_.size()) {
        return false;
    }
    std::copy(bytes.begin(), bytes.end(), prg_ram_.begin());
    return true;
}

Mirroring Mmc1::mirroring() const {
    switch (control_ & 3U) {
    case 0:
        return Mirroring::single_low;
    case 1:
        return Mirroring::single_high;
    case 2:
        return Mirroring::vertical;
    default:
        return Mirroring::horizontal;
    }
}

void Mmc1::state(StateIo& io) {
    state_cartridge(io, cart_);
    io.value(chr_ram_);
    io.value(prg_ram_);
    io.value(shift_);
    io.value(control_);
    io.value(chr0_);
    io.value(chr1_);
    io.value(prg_);
    io.value(cycle_);
    io.value(last_write_);
}

}  // namespace qnes
