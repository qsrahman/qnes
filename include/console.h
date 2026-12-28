#ifndef CONSOLE_H
#define CONSOLE_H

#include <cpu.h>
#include <cpu_bus.h>
#include <irq_source.h>
#include <mapper.h>
#include <observer.h>
#include <ppu.h>

#include <cstdint>
#include <memory>
#include <vector>

namespace qnes {

class StateIo;

/*
 * The console (NTSC unless given a region): the cartridge, the PPU, the CPU's bus and the CPU,
 * advanced by one master clock. A CPU cycle is the unit of time, and the PPU runs three dots for
 * each on NTSC (the master clock is divided by 12 for the CPU and by 4 for the PPU) and 3.2 on PAL
 * (by 16 and by 5): 16 dots to every 5 cycles, three dots in four of them and four in the fifth
 * (https://www.nesdev.org/wiki/Cycle_reference_chart). Components are never run ahead of it. A new
 * console has had its power-on reset scheduled, so it starts at the reset vector.
 */
class Console {
public:
    /* The console owns the cartridge; mapper must not be null. */
    explicit Console(std::unique_ptr<Mapper> mapper, Region region = Region::ntsc);
    Console(const Console&) = delete;
    Console& operator=(const Console&) = delete;

    /* Does what the reset button does: schedules a CPU reset, whose seven cycles run in the next
     * ticks, and resets the PPU's registers. */
    void reset() {
        cpu_.reset();
        ppu_.reset();
    }

    /* The cartridge's battery-backed RAM, to keep between runs, and putting it back (before the
     * first frame): empty and false if the board has none, or the bytes are not its size. */
    std::vector<std::uint8_t> save_ram() const { return mapper_->save_ram(); }
    bool load_ram(const std::vector<std::uint8_t>& bytes) { return mapper_->load_ram(bytes); }

    /*
     * Adds a source of IRQs. The CPU's IRQ line is the OR of all of them, read again at the end of
     * every cycle (after the dots), so what a source says in one cycle is what the CPU polls in
     * it. The source must outlive the console; none is ever removed.
     */
    void add_irq_source(const IrqSource& source) { irq_sources_.push_back(&source); }

    /*
     * Runs one CPU cycle, in which the CPU's bus access is followed by its PPU dots (three, or on
     * PAL three or four). A write
     * to $4014 starts an OAM DMA (https://www.nesdev.org/wiki/DMA): the cycles after it are held
     * reads, in which the DMA runs in the CPU's place and the dots still run, and the Tick says
     * `held`. So are the cycles of a DMC DMA, which fetches the next sample byte when the APU asks
     * (the halt, a dummy cycle, an alignment cycle if needed and the fetch).
     */
    Tick tick();

    /* Ticks until the beam next leaves the visible lines, which completes a picture in
     * `ppu().frame()`: from line 239 to 240, wherever it starts. It returns early, after the
     * cycle, if an observer asked to stop (`request_stop`), and runs no cycle while that request
     * stands. */
    void run_frame();

    /* Ticks to the next instruction boundary and returns how that tick ended; waits forever if RDY
     * holds a read. */
    m6502_tick_result_t step_instruction();

    /*
     * Debugger hooks (observer.h, debugger.h). The observer, if there is one, is called for every
     * access that reaches the bus and at the end of every cycle; it is not owned, and must outlive
     * its attachment (a null pointer detaches). Without one the cost is a test of a null pointer
     * per access. `request_stop` is for the observer's use: it ends `run_frame`, and stays until
     * `clear_stop`.
     */
    void set_observer(Observer* observer) { observer_ = observer; }
    Observer* observer() const { return observer_; }
    void request_stop() { stop_ = true; }
    void clear_stop() { stop_ = false; }
    bool stop_requested() const { return stop_; }

    std::uint64_t cpu_cycles() const { return cpu_.cycle_count(); }
    /* The PPU dots run so far, from power-on. */
    std::uint64_t ppu_dots() const { return ppu_.dots(); }

    Region region() const { return ppu_.region(); }

    /* The CPU; its bus is the console's, which runs the PPU with each access. */
    auto& cpu() { return cpu_; }
    CpuBus& bus() { return bus_; }
    Ppu& ppu() { return ppu_; }
    /* How the cartridge arranges the nametables now (a mapper can change it). */
    Mirroring mirroring() const { return mapper_->mirroring(); }
    /* The controller in port 0 or 1, whose buttons the caller sets. */
    Controller& controller(unsigned port) { return bus_.controller(port); }

    /*
     * The whole machine as bytes (state.h): CPU, PPU, APU, RAM, controllers, DMA and the board's
     * registers and RAM, at any cycle, but not the ROM, the host's buttons or the audio waiting to
     * be taken (the resampler and filters start over on a load). Meant for the same build and
     * the same cartridge: `load_state` fails, leaving the console as it was, for a file that is
     * not such a state, is cut or altered (it has a CRC-32), or belongs to another cartridge.
     * Not const: it goes through the same code as the load.
     */
    std::vector<std::uint8_t> save_state();
    [[nodiscard]] bool load_state(const std::vector<std::uint8_t>& file);

private:
    /*
     * The CPU's bus: the memory map, with the cycle's PPU dots run after each access and the
     * NMI pin handed to the CPU after each dot. The CPU polls its interrupt lines at the end of the
     * cycle, so it sees the pin as the cycle's own dots left it.
     */
    class CycleBus {
    public:
        explicit CycleBus(Console& console) : console_(console) {}

        std::uint8_t read(std::uint16_t address, Access kind) {
            if (console_.dma_ == Dma::running || console_.dmc_ == DmcDma::halting) {
                /* RDY holds this cycle: a DMA has the bus. */
                console_.held_cycle(address, kind);
                console_.run_dots();
                return console_.bus_.data_bus();
            }
            const std::uint8_t value = console_.bus_read(address, kind, Master::cpu);

            console_.run_dots();
            return value;
        }
        void write(std::uint16_t address, std::uint8_t value, Access kind) {
            console_.bus_write(address, value, kind, Master::cpu);
            if (address == oam_dma_address) {
                console_.dma_ = Dma::requested;
                console_.dma_page_ = value;
            }
            console_.run_dots();
        }
        std::uint8_t peek(std::uint16_t address) { return console_.bus_.peek(address); }

    private:
        Console& console_;
    };

    void run_dots();
    /* The bus's own accesses, told to the observer. */
    std::uint8_t bus_read(std::uint16_t address, Access kind, Master master);
    void bus_write(std::uint16_t address, std::uint8_t value, Access kind, Master master);
    void state(StateIo& io);
    std::vector<std::uint8_t> payload();
    void held_cycle(std::uint16_t address, Access kind);
    void dma_cycle();
    void dmc_cycle(std::uint16_t address, Access kind);
    void dmc_fetch();
    void start_dmc_dma();
    /* Whether the CPU cycle about to run is a get cycle (an even number, see cycle_), when the
     * APU's DMA reads; the other half is a put cycle. */
    bool next_is_get() const { return (cycle_ + 1) % 2 == 0; }

    /* Where an OAM DMA is: asked for by the write, running with the CPU held, or done and waiting
     * for the CPU to be let go. */
    enum class Dma { idle, requested, running, finished };
    static constexpr std::uint16_t oam_dma_address = 0x4014;

    /* The order of members is the order of construction: each refers to the one before it. */
    std::unique_ptr<Mapper> mapper_;
    Ppu ppu_;
    CpuBus bus_;
    CycleBus cycle_bus_;
    Cpu<CycleBus> cpu_;

    Observer* observer_ = nullptr;  // not part of a state; the debugger's, if any
    bool stop_ = false;

    std::vector<const IrqSource*> irq_sources_;
    bool irq_before_ = false;  // the sources' OR as of the end of the previous cycle
    bool nmi_pin_ = false;     // the level the CPU's NMI line was last given, as it holds it
    /* The dots a CPU cycle runs, in fifths of a dot: 15 for NTSC (3), 16 for PAL (3.2). A cycle adds
     * them to `dot_fifths_left_`, runs the whole dots in it and keeps the rest. */
    unsigned dot_fifths_per_cycle_ = 15;
    unsigned dot_fifths_left_ = 0;

    /* The DMC's DMA: holding the CPU, running its halt, dummy and alignment cycles inside a running
     * OAM DMA (`with_oam`), or done and waiting for the CPU to be let go. */
    enum class DmcDma { idle, halting, with_oam, finished };

    Dma dma_ = Dma::idle;
    std::uint8_t dma_page_ = 0;
    unsigned dma_step_ = 0;     // the held cycles run
    unsigned dma_cycles_ = 0;   // all the held cycles of this DMA: 513, or 514 with the alignment
    std::uint8_t dma_byte_ = 0;  // what the last read of the DMA got

    DmcDma dmc_ = DmcDma::idle;
    unsigned dmc_step_ = 0;  // the held cycles of this DMC DMA run
    /* The number of the CPU cycle last run (`m6502_cycle_info_t::cycle`): the next is one more.
     * The halves of the APU clock follow the parity of this number: a get cycle is an even one. */
    std::uint64_t cycle_ = ~std::uint64_t{0};
};

inline std::uint8_t Console::bus_read(std::uint16_t address, Access kind, Master master) {
    const std::uint8_t value = bus_.read(address, kind);

    if (observer_ != nullptr) {
        observer_->access({address, value, false, kind, master});
    }
    return value;
}

inline void Console::bus_write(std::uint16_t address, std::uint8_t value, Access kind,
                               Master master) {
    bus_.write(address, value, kind);
    if (observer_ != nullptr) {
        observer_->access({address, value, true, kind, master});
    }
}

}  // namespace qnes

#endif
