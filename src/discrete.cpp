/* Mappers 2, 3, 7 and 66. */
#include <discrete.h>
#include <state.h>

#include <utility>

namespace qnes {

namespace {

constexpr std::uint16_t prg_start = 0x8000;
constexpr std::size_t prg_16k = 16384;
constexpr std::size_t prg_32k = 32768;
constexpr std::size_t chr_size = 8192;

/* A CHR that is 8 KB of ROM, or has none and is RAM; the other board sizes are refused. */
bool chr_is_8k(const Cartridge& cart) {
    return cart.chr_ram ? cart.chr.empty() : cart.chr.size() == chr_size;
}

std::uint8_t chr_read(const Cartridge& cart, const std::array<std::uint8_t, 8192>& ram,
                      std::uint16_t address) {
    const std::size_t index = address & (chr_size - 1);

    return cart.chr_ram ? ram[index] : cart.chr[index];
}

void chr_write(const Cartridge& cart, std::array<std::uint8_t, 8192>& ram, std::uint16_t address,
               std::uint8_t value) {
    if (cart.chr_ram) {
        ram[address & (chr_size - 1)] = value;
    }
}

}  // namespace

std::unique_ptr<Uxrom> Uxrom::create(Cartridge cart) {
    if (cart.mapper != 2 || cart.prg.size() < 2 * prg_16k || !chr_is_8k(cart)) {
        return nullptr;
    }
    return std::unique_ptr<Uxrom>(new Uxrom(std::move(cart)));
}

Uxrom::Uxrom(Cartridge cart) : cart_(std::move(cart)) {}

std::optional<std::uint8_t> Uxrom::cpu_read(std::uint16_t address) {
    if (address < prg_start) {
        return std::nullopt;
    }
    const std::size_t last = cart_.prg.size() / prg_16k - 1;
    const std::size_t bank = address < 0xC000 ? bank_ : last;

    return cart_.prg[bank * prg_16k + (address & (prg_16k - 1))];
}

void Uxrom::cpu_write(std::uint16_t address, std::uint8_t value) {
    if (address >= prg_start) {
        bank_ = value % (cart_.prg.size() / prg_16k);
    }
}

std::uint8_t Uxrom::ppu_read(std::uint16_t address) {
    return chr_read(cart_, chr_ram_, address);
}

void Uxrom::ppu_write(std::uint16_t address, std::uint8_t value) {
    chr_write(cart_, chr_ram_, address, value);
}

std::unique_ptr<Cnrom> Cnrom::create(Cartridge cart) {
    if (cart.mapper != 3 || (cart.prg.size() != prg_16k && cart.prg.size() != prg_32k) ||
        cart.chr_ram || cart.chr.empty()) {
        return nullptr;
    }
    return std::unique_ptr<Cnrom>(new Cnrom(std::move(cart)));
}

Cnrom::Cnrom(Cartridge cart) : cart_(std::move(cart)) {}

std::optional<std::uint8_t> Cnrom::cpu_read(std::uint16_t address) {
    if (address < prg_start) {
        return std::nullopt;
    }
    /* A 16 KB ROM repeats: the size is a power of two, so masking does it. */
    return cart_.prg[(address - prg_start) & (cart_.prg.size() - 1)];
}

void Cnrom::cpu_write(std::uint16_t address, std::uint8_t value) {
    if (address >= prg_start) {
        bank_ = value % (cart_.chr.size() / chr_size);
    }
}

std::uint8_t Cnrom::ppu_read(std::uint16_t address) {
    return cart_.chr[bank_ * chr_size + (address & (chr_size - 1))];
}

std::unique_ptr<Axrom> Axrom::create(Cartridge cart) {
    if (cart.mapper != 7 || cart.prg.empty() || cart.prg.size() % prg_32k != 0 ||
        !chr_is_8k(cart)) {
        return nullptr;
    }
    return std::unique_ptr<Axrom>(new Axrom(std::move(cart)));
}

Axrom::Axrom(Cartridge cart) : cart_(std::move(cart)) {}

std::optional<std::uint8_t> Axrom::cpu_read(std::uint16_t address) {
    if (address < prg_start) {
        return std::nullopt;
    }
    return cart_.prg[bank_ * prg_32k + (address - prg_start)];
}

void Axrom::cpu_write(std::uint16_t address, std::uint8_t value) {
    if (address >= prg_start) {
        bank_ = (value & 0x07U) % (cart_.prg.size() / prg_32k);
        mirroring_ = (value & 0x10U) ? Mirroring::single_high : Mirroring::single_low;
    }
}

std::uint8_t Axrom::ppu_read(std::uint16_t address) {
    return chr_read(cart_, chr_ram_, address);
}

void Axrom::ppu_write(std::uint16_t address, std::uint8_t value) {
    chr_write(cart_, chr_ram_, address, value);
}

std::unique_ptr<Gxrom> Gxrom::create(Cartridge cart) {
    if (cart.mapper != 66 || cart.prg.empty() || cart.prg.size() % prg_32k != 0 || cart.chr_ram ||
        cart.chr.empty() || cart.chr.size() % chr_size != 0) {
        return nullptr;
    }
    return std::unique_ptr<Gxrom>(new Gxrom(std::move(cart)));
}

Gxrom::Gxrom(Cartridge cart) : cart_(std::move(cart)) {}

std::optional<std::uint8_t> Gxrom::cpu_read(std::uint16_t address) {
    if (address < prg_start) {
        return std::nullopt;
    }
    return cart_.prg[prg_bank_ * prg_32k + (address - prg_start)];
}

void Gxrom::cpu_write(std::uint16_t address, std::uint8_t value) {
    if (address >= prg_start) {
        prg_bank_ = ((value >> 4) & 0x03U) % (cart_.prg.size() / prg_32k);
        chr_bank_ = (value & 0x03U) % (cart_.chr.size() / chr_size);
    }
}

std::uint8_t Gxrom::ppu_read(std::uint16_t address) {
    return cart_.chr[chr_bank_ * chr_size + (address & (chr_size - 1))];
}

void Uxrom::state(StateIo& io) {
    state_cartridge(io, cart_);
    io.value(chr_ram_);
    io.bounded(bank_, cart_.prg.size() / prg_16k);
}

void Cnrom::state(StateIo& io) {
    state_cartridge(io, cart_);
    io.bounded(bank_, cart_.chr.size() / chr_size);
}

void Axrom::state(StateIo& io) {
    state_cartridge(io, cart_);
    io.value(chr_ram_);
    io.bounded(bank_, cart_.prg.size() / prg_32k);
    io.choice(mirroring_, Mirroring::single_high);
}

void Gxrom::state(StateIo& io) {
    state_cartridge(io, cart_);
    io.bounded(prg_bank_, cart_.prg.size() / prg_32k);
    io.bounded(chr_bank_, cart_.chr.size() / chr_size);
}

}  // namespace qnes
