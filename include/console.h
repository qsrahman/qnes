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

    /* Runs one CPU cycle, in which the CPU's bus access is followed by the three PPU dots. */
    Tick tick() { return cpu_.tick(); }

    /* Ticks until the beam next leaves the visible lines, which completes a picture in
     * `ppu().frame()`: from line 239 to 240, wherever it starts. */
    void run_frame();

    /* Ticks to the next instruction boundary and returns how that tick ended; waits forever if RDY
     * holds a read. */
    m6502_tick_result_t step_instruction();

    std::uint64_t cpu_cycles() const { return cpu_.cycle_count(); }
    /* The PPU dots run so far, from power-on. */
    std::uint64_t ppu_dots() const { return ppu_.dots(); }

    /* The CPU; its bus is the console's, which runs the PPU with each access. */
    auto& cpu() { return cpu_; }
    CpuBus& bus() { return bus_; }
    Ppu& ppu() { return ppu_; }
    /* The controller in port 0 or 1, whose buttons the caller sets. */
    Controller& controller(unsigned port) { return bus_.controller(port); }

private:
    /*
     * The CPU's bus: the memory map, with the cycle's three PPU dots run after each access and the
     * NMI pin handed to the CPU after each dot. The CPU polls its interrupt lines at the end of the
     * cycle, so it sees the pin as the cycle's own dots left it.
     */
    class CycleBus {
    public:
        explicit CycleBus(Console& console) : console_(console) {}

        std::uint8_t read(std::uint16_t address, Access kind) {
            const std::uint8_t value = console_.bus_.read(address, kind);

            console_.run_dots();
            return value;
        }
        void write(std::uint16_t address, std::uint8_t value, Access kind) {
            console_.bus_.write(address, value, kind);
            console_.run_dots();
        }
        std::uint8_t peek(std::uint16_t address) { return console_.bus_.peek(address); }

    private:
        Console& console_;
    };

    void run_dots();

    /* The order of members is the order of construction: each refers to the one before it. */
    std::unique_ptr<Mapper> mapper_;
    Ppu ppu_;
    CpuBus bus_;
    CycleBus cycle_bus_;
    Cpu<CycleBus> cpu_;
};

}  // namespace qnes

#endif
