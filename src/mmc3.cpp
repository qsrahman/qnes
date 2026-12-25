/* Mapper 4: https://www.nesdev.org/wiki/MMC3, and its clones 74 and 191, which differ in what part
 * of the CHR bank numbers is RAM. */
#include <mmc3.h>
#include <state.h>

namespace qnes {

using namespace board;

/* Mapper 4, or a clone: mapper 74 and 191 have CHR ROM only (191 in the 128 KB size the wiki gives
 * its plain behavior for; a 256 KB one has an outer bank register, which is not modeled). PRG is
 * at least 16 KB; the CHR sizes every board needs are the base's check. */
bool Mmc3::accepts(const Cartridge& cart) {
    const bool clone = cart.mapper == 74 || cart.mapper == 191;

    if (cart.mapper != 4 && !clone) {
        return false;
    }
    if (clone && (cart.chr_ram || (cart.mapper == 191 && cart.chr.size() != 128 * chr_1k))) {
        return false;
    }
    return cart.prg.size() >= 2 * prg_8k;
}

void Mmc3::update_banks() {
    const std::size_t last = prg_banks(prg_8k) - 1;
    const bool swapped = (select_ & 0x40U) != 0;  // PRG mode 1: R6 at $C000, the fixed one at $8000
    const std::size_t r6 = bank_[6] & 0x3FU;

    map_prg(0x8000, prg_8k, swapped ? last - 1 : r6);
    map_prg(0xA000, prg_8k, bank_[7] & 0x3FU);
    map_prg(0xC000, prg_8k, swapped ? r6 : last - 1);
    map_prg(0xE000, prg_8k, last);
    for (std::uint16_t address = 0; address < 0x2000; address += chr_1k) {
        const std::size_t bank = chr_bank(address);

        if (const auto page = chr_ram_page(bank)) {
            map_chr_ram(address, chr_1k, *page);
        } else {
            map_chr(address, chr_1k, bank);
        }
    }
}

void Mmc3::write_register(std::uint16_t address, std::uint8_t value) {
    const bool odd = (address & 1U) != 0;

    switch ((address >> 13) & 3U) {
    case 0:
        if (odd) {
            bank_[select_ & 7U] = value;
        } else {
            select_ = value;
        }
        update_banks();
        break;
    case 1:
        if (odd) {
            prg_ram_on_ = (value & 0x80U) != 0;
            prg_ram_protect_ = (value & 0x40U) != 0;
        } else if (cart_.mirroring != Mirroring::four_screen) {
            mirroring_ = (value & 1U) ? Mirroring::horizontal : Mirroring::vertical;
        }
        break;
    case 2:
        if (odd) {
            counter_ |= 0x80U;
            reload_ = true;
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

void Mmc3::ppu_address(std::uint16_t address, std::uint64_t dot) {
    const bool high = (address & 0x1000U) != 0;

    if (high && !a12_) {
        /* The dot of the fall is never after the rise's, but a state file can say so. */
        if (dot >= a12_fell_ && dot - a12_fell_ >= a12_low_dots) {
            clock_counter();
        }
    } else if (!high && a12_) {
        a12_fell_ = dot;
    }
    a12_ = high;
}

void Mmc3::clock_counter() {
    const bool was_zero = counter_ == 0;

    if (was_zero || reload_) {
        counter_ = latch_;
        reload_ = false;
    } else {
        --counter_;
    }
    if (counter_ == 0 && irq_enabled_ && (!old_irq() || !was_zero)) {
        irq_ = true;
    }
}

void Mmc3::board_state(StateIo& io) {
    io.value(chr_ram_);
    io.value(prg_ram_);
    io.value(bank_);
    io.value(select_);
    io.choice(mirroring_, Mirroring::single_high);
    io.value(prg_ram_on_);
    io.value(prg_ram_protect_);
    io.value(latch_);
    io.value(counter_);
    io.value(reload_);
    io.value(irq_enabled_);
    io.value(irq_);
    io.value(a12_);
    io.value(a12_fell_);
}

}  // namespace qnes
