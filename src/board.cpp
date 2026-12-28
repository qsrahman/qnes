#include <board.h>
#include <state.h>

#include <algorithm>

namespace qnes {

using namespace board;

Board::Board(Cartridge cart) : cart_(std::move(cart)), mirroring_(cart_.mirroring) {}

bool Board::fits(const Cartridge& cart) {
    return cart.prg.size() >= prg_8k && cart.prg.size() % prg_8k == 0 &&
           (cart.chr_ram ? cart.chr.empty() : !cart.chr.empty() && cart.chr.size() % chr_1k == 0);
}

std::optional<std::uint8_t> Board::cpu_read(std::uint16_t address) {
    if (address >= prg_start) {
        return prg_page_[(address - prg_start) / prg_8k][address & (prg_8k - 1)];
    }
    if (address >= prg_ram_start && prg_ram_on_) {
        return prg_ram_[prg_ram_offset_ + address - prg_ram_start];
    }
    return std::nullopt;
}

void Board::cpu_write(std::uint16_t address, std::uint8_t value) {
    if (address >= prg_start) {
        write_register(address, value);
    } else {
        if (address >= prg_ram_start && prg_ram_on_ && !prg_ram_protect_) {
            prg_ram_[prg_ram_offset_ + address - prg_ram_start] = value;
        }
        write_low_register(address, value);
    }
}

std::uint8_t Board::ppu_read(std::uint16_t address) {
    return chr_page_[(address >> 10) & 7U][address & (chr_1k - 1)];
}

void Board::ppu_write(std::uint16_t address, std::uint8_t value) {
    const unsigned slot = (address >> 10) & 7U;

    if (chr_writable_[slot]) {
        chr_page_[slot][address & (chr_1k - 1)] = value;
    }
}

void Board::map_prg(std::uint16_t address, std::size_t size, std::size_t bank) {
    const std::size_t first = (address - prg_start) / prg_8k;

    for (std::size_t slot = 0; slot < size / prg_8k; ++slot) {
        prg_page_[first + slot] = &cart_.prg[(bank * size + slot * prg_8k) % cart_.prg.size()];
    }
}

void Board::place_chr(std::uint8_t* base, std::size_t total, bool writable, std::uint16_t address,
                      std::size_t size, std::size_t bank) {
    const std::size_t first = address / chr_1k;

    for (std::size_t slot = 0; slot < size / chr_1k; ++slot) {
        chr_page_[first + slot] = base + (bank * size + slot * chr_1k) % total;
        chr_writable_[first + slot] = writable;
    }
}

void Board::map_chr(std::uint16_t address, std::size_t size, std::size_t bank) {
    if (cart_.chr_ram) {
        map_chr_ram(address, size, bank);
    } else {
        place_chr(cart_.chr.data(), cart_.chr.size(), false, address, size, bank);
    }
}

void Board::map_chr_ram(std::uint16_t address, std::size_t size, std::size_t bank) {
    place_chr(chr_ram_.data(), chr_ram_.size(), true, address, size, bank);
}

std::size_t Board::prg_banks(std::size_t size) const {
    return std::max<std::size_t>(cart_.prg.size() / size, 1);
}

std::size_t Board::chr_banks(std::size_t size) const {
    return std::max<std::size_t>((cart_.chr_ram ? chr_ram_.size() : cart_.chr.size()) / size, 1);
}

std::uint8_t Board::with_bus_conflict(std::uint16_t address, std::uint8_t value) const {
    return value & prg_page_[(address - prg_start) / prg_8k][address & (prg_8k - 1)];
}

void Board::use_prg_ram(bool battery_backed, std::size_t size) {
    prg_ram_.assign(size, 0);
    prg_ram_on_ = true;
    prg_ram_saved_ = battery_backed && cart_.battery;
}

void Board::map_prg_ram(std::size_t bank) {
    prg_ram_offset_ = (bank * prg_8k) % prg_ram_.size();
}

void Board::state_prg_ram(StateIo& io) {
    for (std::uint8_t& byte : prg_ram_) {
        io.value(byte);
    }
}

std::vector<std::uint8_t> Board::save_ram() const {
    if (!prg_ram_saved_) {
        return {};
    }
    return std::vector<std::uint8_t>(prg_ram_.begin(), prg_ram_.end());
}

bool Board::load_ram(const std::vector<std::uint8_t>& bytes) {
    if (!prg_ram_saved_ || bytes.size() != prg_ram_.size()) {
        return false;
    }
    std::copy(bytes.begin(), bytes.end(), prg_ram_.begin());
    return true;
}

void Board::state(StateIo& io) {
    state_cartridge(io, cart_);
    board_state(io);
    update_banks();  // any register value maps safely, so also after a failed load
}

}  // namespace qnes
