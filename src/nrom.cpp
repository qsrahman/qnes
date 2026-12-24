/* Mapper 0: https://www.nesdev.org/wiki/NROM */
#include <nrom.h>
#include <state.h>

#include <utility>

namespace qnes {

namespace {

constexpr std::uint16_t prg_ram_start = 0x6000;
constexpr std::uint16_t prg_start = 0x8000;  // the RAM ends where the ROM starts
constexpr std::size_t prg_16k = 16384;
constexpr std::size_t prg_32k = 32768;
constexpr std::size_t chr_size = 8192;

}  // namespace

std::unique_ptr<Nrom> Nrom::create(Cartridge cart) {
    if (cart.mapper != 0 || (cart.prg.size() != prg_16k && cart.prg.size() != prg_32k) ||
        (!cart.chr_ram && cart.chr.size() != chr_size)) {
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
    const std::size_t index = address & (chr_size - 1);

    return cart_.chr_ram ? chr_ram_[index] : cart_.chr[index];
}

void Nrom::ppu_write(std::uint16_t address, std::uint8_t value) {
    if (cart_.chr_ram) {
        chr_ram_[address & (chr_size - 1)] = value;
    }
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
