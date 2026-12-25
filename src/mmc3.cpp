/* Mapper 4: https://www.nesdev.org/wiki/MMC3, and its clones 74 and 191, which differ in what part
 * of the CHR bank numbers is RAM. */
#include <board.h>
#include <mmc3.h>
#include <state.h>

#include <utility>

namespace qnes {

namespace {

using namespace board;

}  // namespace

std::unique_ptr<Mmc3> Mmc3::create(Cartridge cart) {
    const bool clone = cart.mapper == 74 || cart.mapper == 191;

    if ((cart.mapper != 4 && !clone) || cart.prg.size() < 2 * prg_8k ||
        cart.prg.size() % prg_8k != 0 ||
        (cart.chr_ram ? !cart.chr.empty() : cart.chr.empty() || cart.chr.size() % chr_1k != 0)) {
        return nullptr;
    }
    /* The clones have CHR ROM; 191 only in the 128 KB size the wiki gives its plain behavior for
     * (a 256 KB one has an outer bank register, which is not modeled). */
    if (clone && (cart.chr_ram || (cart.mapper == 191 && cart.chr.size() != 128 * chr_1k))) {
        return nullptr;
    }
    return std::unique_ptr<Mmc3>(new Mmc3(std::move(cart)));
}

Mmc3::Mmc3(Cartridge cart) : cart_(std::move(cart)), mirroring_(cart_.mirroring) {}

std::size_t Mmc3::prg_bank(std::uint16_t address) const {
    const std::size_t banks = cart_.prg.size() / prg_8k;
    const bool swapped = (select_ & 0x40U) != 0;  // PRG mode 1: R6 at $C000, the fixed one at $8000

    switch ((address >> 13) & 3U) {
    case 0:  // $8000
        return swapped ? banks - 2 : (bank_[6] & 0x3FU) % banks;
    case 1:  // $A000
        return (bank_[7] & 0x3FU) % banks;
    case 2:  // $C000
        return swapped ? (bank_[6] & 0x3FU) % banks : banks - 2;
    default:  // $E000
        return banks - 1;
    }
}

std::optional<std::uint8_t> Mmc3::cpu_read(std::uint16_t address) {
    if (address < prg_ram_start) {
        return std::nullopt;
    }
    if (address < prg_start) {
        if (!ram_enabled_) {
            return std::nullopt;
        }
        return prg_ram_[address - prg_ram_start];
    }
    return cart_.prg[prg_bank(address) * prg_8k + (address & (prg_8k - 1))];
}

void Mmc3::cpu_write(std::uint16_t address, std::uint8_t value) {
    if (address >= prg_ram_start && address < prg_start) {
        if (ram_enabled_ && !ram_write_protected_) {
            prg_ram_[address - prg_ram_start] = value;
        }
        return;
    }
    if (address < prg_start) {
        return;
    }
    const bool odd = (address & 1U) != 0;

    switch ((address >> 13) & 3U) {
    case 0:
        if (odd) {
            bank_[select_ & 7U] = value;
        } else {
            select_ = value;
        }
        break;
    case 1:
        if (odd) {
            ram_enabled_ = (value & 0x80U) != 0;
            ram_write_protected_ = (value & 0x40U) != 0;
        } else if (cart_.mirroring != Mirroring::four_screen) {
            mirroring_ = (value & 1U) ? Mirroring::horizontal : Mirroring::vertical;
        }
        break;
    case 2:
        if (odd) {
            counter_ = 0;
        } else {
            latch_ = value;
        }
        break;
    default:
        if (odd) {
            irq_enabled_ = true;
        } else {
            irq_enabled_ = false;
            irq_ = false;
        }
        break;
    }
}

/* The 1 KB CHR bank the window at address shows, before it wraps to the size of the memory. */
std::size_t Mmc3::chr_bank(std::uint16_t address) const {
    const unsigned slot = (address >> 10) & 7U;  // the eight 1 KB windows
    /* With the inversion bit the two halves of the pattern space trade their bank registers. */
    const unsigned window = (select_ & 0x80U) ? slot ^ 4U : slot;

    if (window < 4) {  // R0 and R1: 2 KB banks, the low bit of the number left out
        return (bank_[window >> 1] & 0xFEU) + (window & 1U);
    }
    return bank_[window - 2];  // R2 to R5
}

/*
 * Where the clones put their 2 KB of CHR RAM, a page of 1 KB each, in the bank numbers. Mapper 74:
 * banks 8 and 9. Mapper 191: the numbers with bit 7 set (the CHR A17 line), of which the low bit
 * names the page; the wiki does not say how a bank number maps to the RAM, so that is a choice.
 */
std::optional<std::size_t> Mmc3::chr_ram_page(std::size_t bank) const {
    if (cart_.mapper == 74 && (bank == 8 || bank == 9)) {
        return bank - 8;
    }
    if (cart_.mapper == 191 && (bank & 0x80U) != 0) {
        return bank & 1U;
    }
    return std::nullopt;
}

std::size_t Mmc3::chr_index(std::size_t bank, std::uint16_t address) const {
    const std::size_t size = cart_.chr_ram ? chr_8k : cart_.chr.size();

    return (bank % (size / chr_1k)) * chr_1k + (address & (chr_1k - 1));
}

/* The byte of CHR RAM that the 1 KB bank shows at address, or null where it shows ROM. */
std::uint8_t* Mmc3::chr_ram_at(std::size_t bank, std::uint16_t address) {
    if (const auto page = chr_ram_page(bank)) {
        return &chr_ram_[*page * chr_1k + (address & (chr_1k - 1))];
    }
    return cart_.chr_ram ? &chr_ram_[chr_index(bank, address)] : nullptr;
}

std::uint8_t Mmc3::ppu_read(std::uint16_t address) {
    const std::uint16_t at = address & 0x1FFFU;
    const std::size_t bank = chr_bank(at);

    if (const std::uint8_t* ram = chr_ram_at(bank, at)) {
        return *ram;
    }
    return cart_.chr[chr_index(bank, at)];
}

void Mmc3::ppu_write(std::uint16_t address, std::uint8_t value) {
    const std::uint16_t at = address & 0x1FFFU;

    if (std::uint8_t* ram = chr_ram_at(chr_bank(at), at)) {
        *ram = value;  // a write to ROM is lost
    }
}

void Mmc3::ppu_address(std::uint16_t address, std::uint64_t dot) {
    const bool high = (address & 0x1000U) != 0;

    if (high && !a12_) {
        if (dot - a12_fell_ >= a12_low_dots) {
            clock_counter();
        }
    } else if (!high && a12_) {
        a12_fell_ = dot;
    }
    a12_ = high;
}

void Mmc3::clock_counter() {
    if (counter_ == 0) {
        counter_ = latch_;
    } else {
        --counter_;
    }
    if (counter_ == 0 && irq_enabled_) {
        irq_ = true;
    }
}

std::vector<std::uint8_t> Mmc3::save_ram() const {
    return battery_ram(cart_, prg_ram_);
}

bool Mmc3::load_ram(const std::vector<std::uint8_t>& bytes) {
    return load_battery_ram(cart_, prg_ram_, bytes);
}

void Mmc3::state(StateIo& io) {
    state_cartridge(io, cart_);
    io.value(chr_ram_);
    io.value(prg_ram_);
    io.value(bank_);
    io.value(select_);
    io.choice(mirroring_, Mirroring::single_high);
    io.value(ram_enabled_);
    io.value(ram_write_protected_);
    io.value(latch_);
    io.value(counter_);
    io.value(irq_enabled_);
    io.value(irq_);
    io.value(a12_);
    io.value(a12_fell_);
}

}  // namespace qnes
