#include <cpu_bus.h>
#include <state.h>

namespace qnes {

namespace {

constexpr std::uint16_t ram_end = 0x1FFF;
constexpr std::uint16_t ram_mask = 0x07FF;
constexpr std::uint16_t ppu_end = 0x3FFF;
constexpr std::uint16_t controller_1 = 0x4016;
constexpr std::uint16_t controller_2 = 0x4017;
constexpr std::uint16_t apu_registers_end = 0x4013;
constexpr std::uint16_t cartridge_start = 0x4020;

}  // namespace

CpuBus::CpuBus(Mapper& mapper, Ppu& ppu, Region region)
    : mapper_(mapper), ppu_(ppu), apu_(region) {}

std::uint8_t CpuBus::read(std::uint16_t address, Access) {
    if (address <= ram_end) {
        data_bus_ = ram_[address & ram_mask];
    } else if (address <= ppu_end) {
        data_bus_ = ppu_.read_register(address & 7);
    } else if (address == Apu::status_register) {
        /* The status comes from the APU inside the CPU, so the bus is not driven: bit 5 is the
         * data bus as it was, and the read does not load it. */
        return static_cast<std::uint8_t>((apu_.read_status() & 0xDF) | (data_bus_ & 0x20));
    } else if (address == controller_1 || address == controller_2) {
        /* Bit 0 is the controller's; bits 4-1 are not driven by a standard controller and read 0;
         * bits 7-5 are open bus, the last value on the data bus. */
        const std::uint8_t bit = controllers_[address - controller_1].read();

        data_bus_ = static_cast<std::uint8_t>((data_bus_ & 0xE0) | bit);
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
    if (address == Apu::status_register) {
        return static_cast<std::uint8_t>((apu_.peek_status() & 0xDF) | (data_bus_ & 0x20));
    }
    return data_bus_;
}

bool CpuBus::poke(std::uint16_t address, std::uint8_t value) {
    if (address > ram_end) {
        return false;
    }
    ram_[address & ram_mask] = value;
    return true;
}

void CpuBus::write(std::uint16_t address, std::uint8_t value, Access) {
    data_bus_ = value;
    if (address <= ram_end) {
        ram_[address & ram_mask] = value;
    } else if (address <= ppu_end) {
        ppu_.write_register(address & 7, value);
    } else if (address == controller_1) {
        /* Bit 0 is the strobe, wired to both ports; bits 1-2 go to the expansion port. */
        controllers_[0].set_strobe((value & 1) != 0);
        controllers_[1].set_strobe((value & 1) != 0);
    } else if ((address >= Apu::first_register && address <= apu_registers_end) ||
               address == Apu::status_register || address == Apu::frame_counter_register) {
        apu_.write(address, value);
    } else if (address >= cartridge_start) {
        mapper_.cpu_write(address, value);
    }
}

void CpuBus::state(StateIo& io) {
    io.value(ram_);
    controllers_[0].state(io);
    controllers_[1].state(io);
    apu_.state(io);
    io.value(data_bus_);
}

}  // namespace qnes
