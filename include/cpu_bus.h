#ifndef CPU_BUS_H
#define CPU_BUS_H

#include <apu.h>
#include <controller.h>
#include <cpu.h>
#include <mapper.h>
#include <ppu.h>

#include <array>
#include <cstdint>

namespace qnes {

class StateIo;

/*
 * The CPU's memory map, as the bus of a Cpu<CpuBus>: https://www.nesdev.org/wiki/CPU_memory_map
 *
 *     $0000-$1FFF  2 KB of RAM, repeated every $800
 *     $2000-$3FFF  the PPU's eight registers, repeated every 8 bytes
 *     $4016, $4017 the controller ports (a write to $4016 is the strobe)
 *     $4000-$401F  the rest of the APU and I/O registers (a placeholder for now)
 *     $4020-$FFFF  the cartridge, through its Mapper
 *
 * The PPU drives the bus when it is read, with its own I/O bus latch (not the CPU's). Where
 * nothing drives the bus, a read returns what the data bus last held. The CPU puts every value it
 * reads or writes on the bus, so that is the byte of the last access of any kind; this is why an
 * absolute read of unmapped space returns the high byte of its address, the last operand byte
 * fetched. Whether a write loads the latch is not stated on the wiki's open bus page; the CPU
 * does drive the bus then, which is what is modeled, and the blargg tests will tell.
 */
class CpuBus {
public:
    /* The mapper and the PPU must outlive the bus. */
    CpuBus(Mapper& mapper, Ppu& ppu, Region region = Region::ntsc);

    std::uint8_t read(std::uint16_t address, Access kind);
    void write(std::uint16_t address, std::uint8_t value, Access kind);

    /* What a read of address would return, without its effects: nothing is loaded on the bus and
     * the PPU's registers are not touched (they answer with the data bus). For a debugger or a
     * test that watches memory; it reads the cartridge through Mapper::cpu_read. */
    std::uint8_t peek(std::uint16_t address);

    /* Sets a byte of the internal RAM ($0000-$1FFF, through its mirrors) with no effect on the
     * data bus or anything else, for a debugger. Returns false, and writes nothing, for any other
     * address: a write to a register or the cartridge has effects that are not a poke. */
    bool poke(std::uint16_t address, std::uint8_t value);

    /* The controllers in ports 1 and 2 (`$4016` and `$4017`); the caller sets their buttons. */
    Controller& controller(unsigned port) { return controllers_[port]; }

    /* The APU, which the bus owns with the RAM and the controllers; the console clocks it. */
    Apu& apu() { return apu_; }

    /* The value now on the data bus. */
    std::uint8_t data_bus() const { return data_bus_; }

    /* Saves or loads the state (state.h): the RAM, the controllers, the APU and the data bus. */
    void state(StateIo& io);

private:
    Mapper& mapper_;
    Ppu& ppu_;
    std::array<std::uint8_t, 2048> ram_{};  // zero at start; the real RAM's contents are undefined
    std::array<Controller, 2> controllers_{};
    Apu apu_;
    std::uint8_t data_bus_ = 0;
};

}  // namespace qnes

#endif
