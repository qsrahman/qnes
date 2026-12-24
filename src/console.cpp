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
    cpu_.reset();  // power-on is a reset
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
}

m6502_tick_result_t Console::step_instruction() {
    Tick last = tick();

    while (last.result == M6502_TICK_PROGRESS) {
        last = tick();
    }
    return last.result;
}

}  // namespace qnes
