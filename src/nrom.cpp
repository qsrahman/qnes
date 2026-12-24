/* Mapper 0: https://www.nesdev.org/wiki/NROM */
#include <board.h>
#include <nrom.h>
#include <state.h>

#include <utility>

namespace qnes {

namespace {

using namespace board;

}  // namespace

std::unique_ptr<Nrom> Nrom::create(Cartridge cart) {
    if (cart.mapper != 0 || (cart.prg.size() != prg_16k && cart.prg.size() != prg_32k) ||
        (!cart.chr_ram && cart.chr.size() != chr_8k)) {
        return nullptr;
    }
    // make_unique cannot reach the private constructor.
    return std::unique_ptr<Nrom>(new Nrom(std::move(cart)));
}

Nrom::Nrom(Cartridge cart) : cart_(std::move(cart)) {}

std::optional<std::uint8_t> Nrom::cpu_read(std::uint16_t address) {
    if (address < prg_ram_start) {
        return std::nullopt;
    }
    if (address < prg_start) {
        return prg_ram_[address - prg_ram_start];
    }
    /* The ROM size is a power of two, so a 16 KB ROM repeats by masking. */
    return cart_.prg[(address - prg_start) & (cart_.prg.size() - 1)];
}

void Nrom::cpu_write(std::uint16_t address, std::uint8_t value) {
    /* There are no registers and the PRG is ROM. */
    if (address >= prg_ram_start && address < prg_start) {
        prg_ram_[address - prg_ram_start] = value;
    }
}

std::uint8_t Nrom::ppu_read(std::uint16_t address) {
    return chr_byte(cart_, chr_ram_, address & (chr_8k - 1));
}

void Nrom::ppu_write(std::uint16_t address, std::uint8_t value) {
    chr_store(cart_, chr_ram_, address & (chr_8k - 1), value);
}

Mirroring Nrom::mirroring() const {
    return cart_.mirroring;
}

void Nrom::state(StateIo& io) {
    state_cartridge(io, cart_);
    io.value(chr_ram_);
    io.value(prg_ram_);
}

}  // namespace qnes
