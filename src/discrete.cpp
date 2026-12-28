/* Mappers 2, 3, 7, 11, 34, 66, 71, 79, 140, 148 and 180. */
#include <discrete.h>
#include <state.h>

namespace qnes {

using namespace board;

namespace {

/* The NES 2.0 submapper of mappers 2, 3 and 7 for "bus conflicts occur, producing the bitwise AND
 * of the written value and the value in ROM"; 1 is "do not occur" and 0 is unspecified, which is
 * taken as none (Front Fareast's boards had none, and an iNES 1.0 image cannot say). */
constexpr std::uint8_t bus_conflicts = 2;

/* A CHR that is 8 KB of ROM, or has none and is RAM; the other board sizes are refused. */
bool chr_is_8k(const Cartridge& cart) {
    return cart.chr_ram || cart.chr.size() == chr_8k;
}

}  // namespace

bool Uxrom::accepts(const Cartridge& cart) {
    return cart.mapper == 2 && cart.prg.size() >= 2 * prg_16k && cart.prg.size() % prg_16k == 0 &&
           chr_is_8k(cart);
}

void Uxrom::update_banks() {
    map_prg(prg_start, prg_16k, bank_);
    map_prg(0xC000, prg_16k, prg_banks(prg_16k) - 1);
    map_chr(0, chr_8k, 0);
}

void Uxrom::write_register(std::uint16_t address, std::uint8_t value) {
    if (cart_.submapper == bus_conflicts) {
        value = with_bus_conflict(address, value);
    }
    bank_ = value % prg_banks(prg_16k);
    update_banks();
}

void Uxrom::board_state(StateIo& io) {
    io.value(chr_ram_);
    io.bounded(bank_, prg_banks(prg_16k));
}

bool Cnrom::accepts(const Cartridge& cart) {
    return cart.mapper == 3 && (cart.prg.size() == prg_16k || cart.prg.size() == prg_32k) &&
           !cart.chr_ram && cart.chr.size() % chr_8k == 0;
}

/* A 16 KB ROM is smaller than the window, so it repeats in it. */
void Cnrom::update_banks() {
    map_prg(prg_start, prg_32k, 0);
    map_chr(0, chr_8k, bank_);
}

void Cnrom::write_register(std::uint16_t address, std::uint8_t value) {
    if (cart_.submapper == bus_conflicts) {
        value = with_bus_conflict(address, value);
    }
    bank_ = value % chr_banks(chr_8k);
    update_banks();
}

void Cnrom::board_state(StateIo& io) {
    io.bounded(bank_, chr_banks(chr_8k));
}

bool Axrom::accepts(const Cartridge& cart) {
    return cart.mapper == 7 && cart.prg.size() % prg_32k == 0 && chr_is_8k(cart);
}

void Axrom::update_banks() {
    map_prg(prg_start, prg_32k, bank_);
    map_chr(0, chr_8k, 0);
}

void Axrom::write_register(std::uint16_t address, std::uint8_t value) {
    if (cart_.submapper == bus_conflicts) {
        value = with_bus_conflict(address, value);
    }
    bank_ = (value & 0x07U) % prg_banks(prg_32k);
    mirroring_ = (value & 0x10U) ? Mirroring::single_high : Mirroring::single_low;
    update_banks();
}

void Axrom::board_state(StateIo& io) {
    io.value(chr_ram_);
    io.bounded(bank_, prg_banks(prg_32k));
    io.choice(mirroring_, Mirroring::single_high);
}

bool Gxrom::accepts(const Cartridge& cart) {
    return cart.mapper == 66 && cart.prg.size() % prg_32k == 0 && !cart.chr_ram &&
           cart.chr.size() % chr_8k == 0;
}

void Gxrom::update_banks() {
    map_prg(prg_start, prg_32k, prg_bank_);
    map_chr(0, chr_8k, chr_bank_);
}

void Gxrom::write_register(std::uint16_t, std::uint8_t value) {
    prg_bank_ = ((value >> 4) & 0x03U) % prg_banks(prg_32k);
    chr_bank_ = (value & 0x03U) % chr_banks(chr_8k);
    update_banks();
}

void Gxrom::board_state(StateIo& io) {
    io.bounded(prg_bank_, prg_banks(prg_32k));
    io.bounded(chr_bank_, chr_banks(chr_8k));
}

bool Sa008a::accepts(const Cartridge& cart) {
    return cart.mapper == 148 && cart.prg.size() % prg_32k == 0 && !cart.chr_ram &&
           cart.chr.size() % chr_8k == 0;
}

void Sa008a::update_banks() {
    map_prg(prg_start, prg_32k, prg_bank_);
    map_chr(0, chr_8k, chr_bank_);
}

void Sa008a::write_register(std::uint16_t address, std::uint8_t value) {
    value = with_bus_conflict(address, value);
    prg_bank_ = ((value >> 3) & 0x01U) % prg_banks(prg_32k);
    chr_bank_ = (value & 0x07U) % chr_banks(chr_8k);
    update_banks();
}

void Sa008a::board_state(StateIo& io) {
    io.bounded(prg_bank_, prg_banks(prg_32k));
    io.bounded(chr_bank_, chr_banks(chr_8k));
}

bool ColorDreams::accepts(const Cartridge& cart) {
    return cart.mapper == 11 && cart.prg.size() % prg_32k == 0 && !cart.chr_ram &&
           cart.chr.size() % chr_8k == 0;
}

void ColorDreams::update_banks() {
    map_prg(prg_start, prg_32k, prg_bank_);
    map_chr(0, chr_8k, chr_bank_);
}

void ColorDreams::write_register(std::uint16_t address, std::uint8_t value) {
    if (cart_.submapper == bus_conflicts) {
        value = with_bus_conflict(address, value);
    }
    prg_bank_ = (value & 0x03U) % prg_banks(prg_32k);
    chr_bank_ = (value >> 4) % chr_banks(chr_8k);
    update_banks();
}

void ColorDreams::board_state(StateIo& io) {
    io.bounded(prg_bank_, prg_banks(prg_32k));
    io.bounded(chr_bank_, chr_banks(chr_8k));
}

bool Bnrom::accepts(const Cartridge& cart) {
    return cart.mapper == 34 && cart.submapper != 1 && cart.prg.size() % prg_32k == 0 &&
           chr_is_8k(cart);
}

void Bnrom::update_banks() {
    map_prg(prg_start, prg_32k, bank_);
    map_chr(0, chr_8k, 0);
}

void Bnrom::write_register(std::uint16_t address, std::uint8_t value) {
    if (cart_.submapper == bus_conflicts) {
        value = with_bus_conflict(address, value);
    }
    bank_ = (value & 0x03U) % prg_banks(prg_32k);
    update_banks();
}

void Bnrom::board_state(StateIo& io) {
    io.value(chr_ram_);
    io.bounded(bank_, prg_banks(prg_32k));
}

bool Camerica::accepts(const Cartridge& cart) {
    return cart.mapper == 71 && cart.prg.size() >= 2 * prg_16k && cart.prg.size() % prg_16k == 0 &&
           chr_is_8k(cart);
}

void Camerica::update_banks() {
    map_prg(prg_start, prg_16k, bank_);
    map_prg(0xC000, prg_16k, prg_banks(prg_16k) - 1);
    map_chr(0, chr_8k, 0);
}

void Camerica::write_register(std::uint16_t address, std::uint8_t value) {
    if (address >= 0xC000) {
        bank_ = (value & 0x0FU) % prg_banks(prg_16k);
    } else if (address < 0xA000 && cart_.submapper == 1) {
        mirroring_ = (value & 0x10U) ? Mirroring::single_high : Mirroring::single_low;
    }
    update_banks();
}

void Camerica::board_state(StateIo& io) {
    io.value(chr_ram_);
    io.bounded(bank_, prg_banks(prg_16k));
    io.choice(mirroring_, Mirroring::single_high);
}

bool Nina006::accepts(const Cartridge& cart) {
    return cart.mapper == 79 && cart.prg.size() % prg_32k == 0 && !cart.chr_ram &&
           cart.chr.size() % chr_8k == 0;
}

void Nina006::update_banks() {
    map_prg(prg_start, prg_32k, prg_bank_);
    map_chr(0, chr_8k, chr_bank_);
}

void Nina006::write_low_register(std::uint16_t address, std::uint8_t value) {
    if ((address & 0xE100U) != 0x4100U) {
        return;
    }
    prg_bank_ = ((value >> 3) & 0x01U) % prg_banks(prg_32k);
    chr_bank_ = (value & 0x07U) % chr_banks(chr_8k);
    update_banks();
}

void Nina006::board_state(StateIo& io) {
    io.bounded(prg_bank_, prg_banks(prg_32k));
    io.bounded(chr_bank_, chr_banks(chr_8k));
}

bool Jf11::accepts(const Cartridge& cart) {
    return cart.mapper == 140 && cart.prg.size() % prg_32k == 0 && !cart.chr_ram &&
           cart.chr.size() % chr_8k == 0;
}

void Jf11::update_banks() {
    map_prg(prg_start, prg_32k, prg_bank_);
    map_chr(0, chr_8k, chr_bank_);
}

void Jf11::write_low_register(std::uint16_t address, std::uint8_t value) {
    if (address < prg_ram_start) {
        return;
    }
    prg_bank_ = ((value >> 4) & 0x03U) % prg_banks(prg_32k);
    chr_bank_ = (value & 0x0FU) % chr_banks(chr_8k);
    update_banks();
}

void Jf11::board_state(StateIo& io) {
    io.bounded(prg_bank_, prg_banks(prg_32k));
    io.bounded(chr_bank_, chr_banks(chr_8k));
}

bool Uxrom180::accepts(const Cartridge& cart) {
    return cart.mapper == 180 && cart.prg.size() >= 2 * prg_16k && cart.prg.size() % prg_16k == 0 &&
           chr_is_8k(cart);
}

void Uxrom180::update_banks() {
    map_prg(prg_start, prg_16k, 0);
    map_prg(0xC000, prg_16k, bank_);
    map_chr(0, chr_8k, 0);
}

void Uxrom180::write_register(std::uint16_t address, std::uint8_t value) {
    value = with_bus_conflict(address, value);
    bank_ = (value & 0x07U) % prg_banks(prg_16k);
    update_banks();
}

void Uxrom180::board_state(StateIo& io) {
    io.value(chr_ram_);
    io.bounded(bank_, prg_banks(prg_16k));
}

}  // namespace qnes
