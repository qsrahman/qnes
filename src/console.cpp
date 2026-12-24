#include <console.h>

#include <qnes.h>

#include <cassert>
#include <utility>

namespace qnes {

namespace {

/* The members below dereference the mapper, so the check has to come first. */
std::unique_ptr<Mapper> non_null(std::unique_ptr<Mapper> mapper) {
    assert(mapper != nullptr);
    return mapper;
}

}  // namespace

Console::Console(std::unique_ptr<Mapper> mapper)
    : mapper_(non_null(std::move(mapper))),
      ppu_(*mapper_),
      bus_(*mapper_, ppu_),
      cycle_bus_(*this),
      cpu_(cycle_bus_, ricoh_2a03_config()) {
    add_irq_source(*mapper_);
    add_irq_source(bus_.apu());
    cpu_.reset();  // power-on is a reset
}

Tick Console::tick() {
    if (dma_ == Dma::finished) {
        cpu_.set_rdy(true);
        dma_ = Dma::idle;
    }
    const Tick tick = cpu_.tick();

    if (dma_ == Dma::requested) {
        /*
         * The write cycle is over, and the CPU is held from its next read. The wiki: the halt
         * cycle, an alignment cycle if the halt falls on the wrong half of the APU clock, then 256
         * reads and writes of $2004. Which half the clock is on at power-on is random on the
         * hardware and not given; here the write on an odd CPU cycle is the one that gets the
         * alignment cycle, the usual "513, or 514 on an odd cycle".
         */
        cpu_.set_rdy(false);
        dma_ = Dma::running;
        dma_step_ = 0;
        dma_cycles_ = 513 + static_cast<unsigned>(tick.cycle.cycle % 2);
    }
    return tick;
}

/* One held cycle of the DMA: the halt and alignment ones do nothing, then a read of the source
 * page and a write to $2004 take turns. */
void Console::dma_cycle() {
    const unsigned first_copy = dma_cycles_ - 512;

    if (dma_step_ >= first_copy) {
        const unsigned n = dma_step_ - first_copy;

        if (n % 2 == 0) {
            const std::uint16_t source = static_cast<std::uint16_t>((dma_page_ * 256U) | (n / 2));

            dma_byte_ = bus_.read(source, Access::data);
        } else {
            bus_.write(0x2004, dma_byte_, Access::data);
        }
    }
    if (++dma_step_ == dma_cycles_) {
        dma_ = Dma::finished;
    }
}

void Console::run_frame() {
    while (true) {
        const bool drawing = ppu_.scanline() < Ppu::frame_height;

        (void)tick();
        if (drawing && ppu_.scanline() >= Ppu::frame_height) {
            return;
        }
    }
}

void Console::run_dots() {
    /*
     * The CPU's access comes first, then the cycle's three dots, then the CPU polls for interrupts.
     * Where in the cycle the CPU samples the PPU is not documented (the wiki only says the
     * alignment is fixed per power-up and is one of three), so this is the choice the blargg
     * ppu_vbl_nmi tests allow: reads see the PPU as of the dots before the access, and the NMI poll
     * sees the pin after the dots of its own cycle. With the poll one cycle earlier,
     * 05-nmi_timing and 07-nmi_on_timing fail by 3 dots. This is the one place that decides it.
     */
    for (unsigned i = 0; i < dots_per_cpu_cycle; ++i) {
        ppu_.tick();
        cpu_.set_nmi(ppu_.nmi_line());
    }
    bus_.apu().tick();
    bool irq = false;

    for (const IrqSource* source : irq_sources_) {
        irq = irq || source->irq_asserted();
    }
    cpu_.set_irq(irq);
    mapper_->cpu_cycle();
}

m6502_tick_result_t Console::step_instruction() {
    Tick last = tick();

    while (last.result == M6502_TICK_PROGRESS) {
        last = tick();
    }
    return last.result;
}

}  // namespace qnes
