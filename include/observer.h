#ifndef OBSERVER_H
#define OBSERVER_H

#include <cpu.h>

#include <cstdint>

namespace qnes {

/* Who drove the bus in an access: the CPU, or a DMA that held it. */
enum class Master { cpu, oam_dma, dmc_dma };

/*
 * One access that reached the CPU's bus: the memory map, the PPU and APU registers, the
 * controllers and the cartridge. The cycles of an OAM DMA, in which the CPU's own read is held
 * and goes nowhere, report the DMA's reads and writes (`kind` is `Access::data` for them), and a
 * cycle can have two accesses (a DMC fetch inside an OAM DMA is one of its cycles). A `peek` is
 * not an access.
 */
struct BusAccess {
    std::uint16_t address;
    std::uint8_t value;  // what was read, or written
    bool write;
    Access kind;
    Master master;
};

/* What one CPU cycle was, after its three PPU dots and the APU's tick. */
struct CycleEvent {
    Tick tick;           // the CPU's bus cycle, held or not, and whether it ended an instruction
    unsigned scanline;   // where the PPU's beam is
    unsigned dot;
};

/*
 * What a debugger gives the console to call (Console::set_observer). The calls are made from
 * inside the emulation and must not throw or call back into the console, except
 * `Console::request_stop`. Both do nothing here.
 */
class Observer {
public:
    virtual ~Observer() = default;

    /* An access reached the bus, in the order they happen within the cycle. */
    virtual void access(const BusAccess&) {}
    /* A CPU cycle is over: called once per `Console::tick`, after that cycle's accesses. */
    virtual void cycle(const CycleEvent&) {}
};

}  // namespace qnes

#endif
