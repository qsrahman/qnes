#include <console.h>
#include <state.h>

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

Console::Console(std::unique_ptr<Mapper> mapper, Region region)
    : mapper_(non_null(std::move(mapper))),
      ppu_(*mapper_, region),
      bus_(*mapper_, ppu_, region),
      cycle_bus_(*this),
      cpu_(cycle_bus_, ricoh_2a03_config()) {
    if (region == Region::pal) {
        dot_fifths_per_cycle_ = 16;
    }
    add_irq_source(*mapper_);
    add_irq_source(bus_.apu());
    cpu_.reset();  // power-on is a reset
}

Tick Console::tick() {
    if (dma_ == Dma::finished) {
        dma_ = Dma::idle;
    }
    if (dmc_ == DmcDma::finished) {
        dmc_ = DmcDma::idle;
    }
    cpu_.set_rdy(dma_ != Dma::running && dmc_ != DmcDma::halting);
    const Tick tick = cpu_.tick();

    cycle_ = tick.cycle.cycle;
    if (dma_ == Dma::requested) {
        /*
         * The write cycle is over, and the CPU is held from its next read. The wiki: the halt
         * cycle, an alignment cycle if the halt falls on the wrong half of the APU clock, then 256
         * reads and writes of $2004. Which half the clock is on at power-on is random on the
         * hardware and not given; here the write on an odd CPU cycle is the one that gets the
         * alignment cycle, the usual "513, or 514 on an odd cycle".
         */
        dma_ = Dma::running;
        if (dmc_ == DmcDma::halting) {
            /* The DMC's halt was on this write's cycle, which the CPU does not give up: its halt is
             * the OAM DMA's own, on the next cycle (blargg's sprdma_and_dmc_dma, T+05: 2 cycles, not 4). */
            dmc_ = DmcDma::with_oam;
        }
        dma_step_ = 0;
        dma_cycles_ = 513 + static_cast<unsigned>(tick.cycle.cycle % 2);
    }
    start_dmc_dma();
    if (observer_ != nullptr) {
        observer_->cycle({tick, ppu_.scanline(), ppu_.dot()});
    }
    return tick;
}

/*
 * Starts the DMC's DMA if the APU wants one and none is under way. The CPU is halted from its next
 * read, so that cycle is the halt cycle, and the wiki says a load halts on a get cycle and a
 * reload on a put cycle: the halt waits for a cycle of the right half. A halt on a write cycle
 * does not happen, the halt comes on the next read, which can be the other half: this is how a
 * reload takes 3 cycles and not 4. With an OAM DMA running, which already holds the CPU, the DMC's
 * halt, dummy and alignment cycles are cycles of the OAM DMA too (it goes on through them), and
 * only the fetch takes a get cycle from it (the wiki's DMA page, DMC DMA during OAM DMA).
 */
void Console::start_dmc_dma() {
    const Dmc::Dma request = bus_.apu().dmc().dma_request();

    if (dmc_ != DmcDma::idle || request == Dmc::Dma::none) {
        return;
    }
    if (next_is_get() == (request == Dmc::Dma::load)) {
        dmc_ = dma_ == Dma::running ? DmcDma::with_oam : DmcDma::halting;
        dmc_step_ = 0;
    }
}

void Console::dmc_fetch() {
    Dmc& dmc = bus_.apu().dmc();

    dmc.supply(bus_read(dmc.fetch_address(), Access::data, Master::dmc_dma));
}

void Console::held_cycle(std::uint16_t address, Access kind) {
    if (dmc_ == DmcDma::halting) {
        dmc_cycle(address, kind);
    } else if (dmc_ == DmcDma::with_oam) {
        if (dmc_step_ >= 2 && next_is_get()) {
            dmc_fetch();  // the OAM DMA loses this get cycle, and waits a cycle for its next one
            dmc_ = DmcDma::finished;
            return;
        }
        ++dmc_step_;
        dma_cycle();
        if (dma_ != Dma::running) {
            /* The OAM DMA ended inside the DMC's halt, dummy or alignment cycles: the rest of the
             * DMC's is on its own (the wiki's last two OAM cycles: 1 cycle more, or 3). */
            dmc_ = DmcDma::halting;
        }
    } else {
        dma_cycle();
    }
}

/*
 * One cycle of a DMC DMA with the CPU halted: the halt, a dummy cycle, an alignment cycle if the
 * next is not a get cycle, then the fetch. In the first three the halted CPU repeats its read, the
 * wiki says, with the side effects of a PPU or APU register (that is how a $2007 read is hit). A
 * controller sees one clock for a set of reads in a row, so only the first of them clocks it.
 */
void Console::dmc_cycle(std::uint16_t address, Access kind) {
    if (dmc_step_ >= 2 && next_is_get()) {
        dmc_fetch();
        dmc_ = DmcDma::finished;
        return;
    }
    const bool controller = address == 0x4016 || address == 0x4017;

    if (dmc_step_ == 0 || !controller) {
        (void)bus_read(address, kind, Master::cpu);
    }
    ++dmc_step_;
}

/* One held cycle of the OAM DMA: the halt and alignment ones do nothing, then a read of the source
 * page and a write to $2004 take turns, the reads on get cycles. */
void Console::dma_cycle() {
    const unsigned first_copy = dma_cycles_ - 512;

    if (dma_step_ >= first_copy) {
        const unsigned n = dma_step_ - first_copy;

        if (n % 2 == 0) {
            if (!next_is_get()) {
                return;  // a DMC fetch took a get cycle: the read waits for the next one
            }
            const std::uint16_t source = static_cast<std::uint16_t>((dma_page_ * 256U) | (n / 2));

            dma_byte_ = bus_read(source, Access::data, Master::oam_dma);
        } else {
            bus_write(0x2004, dma_byte_, Access::data, Master::oam_dma);
        }
    }
    if (++dma_step_ == dma_cycles_) {
        dma_ = Dma::finished;
    }
}

void Console::run_frame() {
    while (!stop_) {
        const bool drawing = ppu_.scanline() < Ppu::frame_height;

        (void)tick();
        if (stop_ || (drawing && ppu_.scanline() >= Ppu::frame_height)) {
            return;
        }
    }
}

void Console::run_dots() {
    /*
     * The CPU's access comes first, then the cycle's dots, then the CPU polls for interrupts.
     * Where in the cycle the CPU samples the PPU is not documented (the wiki only says the
     * alignment is fixed per power-up and is one of three), so this is the choice the blargg
     * ppu_vbl_nmi tests allow: reads see the PPU as of the dots before the access, and the NMI poll
     * sees the pin after the dots of its own cycle. With the poll one cycle earlier,
     * 05-nmi_timing and 07-nmi_on_timing fail by 3 dots. This is the one place that decides it.
     */
    /*
     * PAL runs 3.2 dots a cycle, 16 to every 5 cycles (the wiki's Cycle reference chart; "PPU": the
     * PPU divides the master clock by 5 and the CPU by 16). Which of the five cycles gets the
     * fourth dot is the alignment of the CPU and PPU clocks, which the wiki does not give for PAL:
     * here the fifth, counting from power-on, and a reset does not move it.
     */
    dot_fifths_left_ += dot_fifths_per_cycle_;
    const unsigned dots = dot_fifths_left_ / 5;

    dot_fifths_left_ %= 5;
    for (unsigned i = 0; i < dots; ++i) {
        ppu_.tick();
        // The pin changes a few times a frame; the CPU keeps the level, so a repeat is a no-op.
        if (ppu_.nmi_line() != nmi_pin_) {
            nmi_pin_ = ppu_.nmi_line();
            cpu_.set_nmi(nmi_pin_);
        }
    }
    bus_.apu().tick();
    bool irq = false;

    for (const IrqSource* source : irq_sources_) {
        irq = irq || source->irq_asserted();
    }
    /*
     * The CPU is given the line as the sources held it at the end of the previous cycle: one
     * cycle later than the NMI. With the line given at once, blargg's cpu_interrupts_v2 tests
     * 3-nmi_and_irq, 4-irq_and_dma and 5-branch_delays_irq take the IRQ one clock early; with this
     * delay all of them pass (and 1-cli_latency and 2-nmi_and_brk still do). Whether the delay is
     * in the line or in when the APU sets its flag is not told apart by those ROMs.
     */
    cpu_.set_irq(irq_before_);
    irq_before_ = irq;
    mapper_->cpu_cycle();
}

m6502_tick_result_t Console::step_instruction() {
    Tick last = tick();

    while (last.result == M6502_TICK_PROGRESS) {
        last = tick();
    }
    return last.result;
}

namespace {

/* The CPU's snapshot a field at a time, so the bytes do not depend on the struct's padding. */
void state_cpu(StateIo& io, m6502_snapshot_t& s) {
    io.value(s.regs.a);
    io.value(s.regs.x);
    io.value(s.regs.y);
    io.value(s.regs.sp);
    io.value(s.regs.pc);
    io.value(s.regs.p);
    io.value(s.cycles);
    io.value(s.work_addr);
    io.value(s.unindexed_addr);
    io.value(s.opcode);
    io.value(s.step);
    io.value(s.carried_data);
    for (bool* flag : {&s.jammed, &s.index_fixed, &s.store_unmasked, &s.rdy_held, &s.so_edge_pending, &s.so_edge_blocked,
                       &s.interrupt_entry, &s.irq_last_poll, &s.irq_prev_poll, &s.nmi_last_poll, &s.nmi_prev_poll,
                       &s.reset_pending, &s.irq, &s.nmi, &s.nmi_latched, &s.rdy, &s.so}) {
        io.value(*flag);
    }
}

}  // namespace

void Console::state(StateIo& io) {
    m6502_snapshot_t snapshot{};
    Region saved = region();

    /* A state is of one region's console: the dots a cycle runs and the APU's tables differ. */
    io.choice(saved, Region::pal);
    io.require(saved == region());
    if (io.saving()) {
        snapshot = cpu_.snapshot();
    }
    state_cpu(io, snapshot);
    if (io.loading() && io.ok() && !cpu_.restore(snapshot)) {
        io.fail();
    }
    ppu_.state(io);
    if (io.loading()) {
        nmi_pin_ = !ppu_.nmi_line();  // not known to match the CPU's: the next dot tells it
    }
    bus_.state(io);
    io.value(irq_before_);
    io.bounded(dot_fifths_left_, 5U);
    io.choice(dma_, Dma::finished);
    io.value(dma_page_);
    io.value(dma_step_);
    io.value(dma_cycles_);
    io.value(dma_byte_);
    io.choice(dmc_, DmcDma::finished);
    io.value(dmc_step_);
    io.value(cycle_);
    mapper_->state(io);
}

std::vector<std::uint8_t> Console::payload() {
    std::vector<std::uint8_t> bytes;
    StateIo io(bytes);

    state(io);
    return bytes;
}

std::vector<std::uint8_t> Console::save_state() {
    return frame_state(payload());
}

/* The state is read straight into the console; if that fails part-way, what the console held
 * before, saved first, is read back (it passes every check, as it came from here). */
bool Console::load_state(const std::vector<std::uint8_t>& file) {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;

    if (!unframe_state(file, data, size)) {
        return false;
    }
    const std::vector<std::uint8_t> before = payload();
    StateIo io(data, size);

    state(io);
    if (io.done()) {
        return true;
    }
    StateIo back(before.data(), before.size());

    state(back);
    return false;
}

}  // namespace qnes
