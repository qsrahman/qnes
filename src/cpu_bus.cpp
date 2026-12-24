#include <cpu_bus.h>

namespace qnes {

namespace {

constexpr std::uint16_t ram_end = 0x1FFF;
constexpr std::uint16_t ram_mask = 0x07FF;
constexpr std::uint16_t ppu_end = 0x3FFF;
constexpr std::uint16_t cartridge_start = 0x4020;

}  // namespace

CpuBus::CpuBus(Mapper& mapper, Ppu& ppu) : mapper_(mapper), ppu_(ppu) {}

std::uint8_t CpuBus::read(std::uint16_t address, Access) {
    if (address <= ram_end) {
        data_bus_ = ram_[address & ram_mask];
    } else if (address <= ppu_end) {
        data_bus_ = ppu_.read_register(address & 7);
    } else if (address >= cartridge_start) {
        if (const auto value = mapper_.cpu_read(address)) {
            data_bus_ = *value;
        }
    }
    /* Otherwise nothing drives the bus (the APU placeholder included): the latch stays. */
    return data_bus_;
}

std::uint8_t CpuBus::peek(std::uint16_t address) {
    if (address <= ram_end) {
        return ram_[address & ram_mask];
    }
    if (address >= cartridge_start) {
        return mapper_.cpu_read(address).value_or(data_bus_);
    }
    return data_bus_;
}

void CpuBus::write(std::uint16_t address, std::uint8_t value, Access) {
    data_bus_ = value;
    if (address <= ram_end) {
        ram_[address & ram_mask] = value;
    } else if (address <= ppu_end) {
        ppu_.write_register(address & 7, value);
    } else if (address >= cartridge_start) {
        mapper_.cpu_write(address, value);
    }
}

}  // namespace qnes
