#ifndef CONSOLE_H
#define CONSOLE_H

#include <cpu.h>
#include <cpu_bus.h>
#include <mapper.h>
#include <ppu.h>

#include <cstdint>
#include <memory>

namespace qnes {

/*
 * The NTSC console: the cartridge, the PPU, the CPU's bus and the CPU, advanced by one master
 * clock. A CPU cycle is the unit of time, and the PPU runs three dots for each: the master clock
 * is divided by 12 for the CPU and by 4 for the PPU
 * (https://www.nesdev.org/wiki/Cycle_reference_chart). Components are never run ahead of it. A new
 * console has had its power-on reset scheduled, so it starts at the reset vector.
 */
class Console {
public:
    static constexpr unsigned dots_per_cpu_cycle = 3;

    /* The console owns the cartridge; mapper must not be null. */
    explicit Console(std::unique_ptr<Mapper> mapper);
    Console(const Console&) = delete;
    Console& operator=(const Console&) = delete;

    /* Does what the reset button does: schedules a CPU reset, whose seven cycles run in the next
     * ticks, and resets the PPU's registers. */
    void reset() {
        cpu_.reset();
        ppu_.reset();
    }

    /* Runs one CPU cycle and the three PPU dots that go with it. */
    Tick tick();

    /* Ticks to the next instruction boundary and returns how that tick ended; waits forever if RDY
     * holds a read. */
    m6502_tick_result_t step_instruction();

    std::uint64_t cpu_cycles() const { return cpu_.cycle_count(); }
    /* The PPU dots run so far, from power-on. */
    std::uint64_t ppu_dots() const { return ppu_.dots(); }

    Cpu<CpuBus>& cpu() { return cpu_; }
    CpuBus& bus() { return bus_; }
    Ppu& ppu() { return ppu_; }

private:
    /* The order of members is the order of construction: each refers to the one before it. */
    std::unique_ptr<Mapper> mapper_;
    Ppu ppu_;
    CpuBus bus_;
    Cpu<CpuBus> cpu_;
};

}  // namespace qnes

#endif
