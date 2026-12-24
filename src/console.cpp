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
      cpu_(bus_, ricoh_2a03_config()) {
    cpu_.reset();  // power-on is a reset
}

Tick Console::tick() {
    /*
     * The CPU's access comes first, then the cycle's three dots. Where in the cycle the CPU really
     * samples the PPU is not documented (the wiki only says the alignment is fixed per power-up and
     * is one of three), so this is a provisional choice: it matters to register races such as a
     * read of $2002 at the dot vblank starts, and is to be settled with the PPU timing test ROMs
     * (PLAN.md, Open decisions). This is the one place that decides it.
     */
    const Tick tick = cpu_.tick();

    for (unsigned i = 0; i < dots_per_cpu_cycle; ++i) {
        ppu_.tick();
    }
    /* The pin is seen from the next cycle on: the CPU edge-detects it between ticks. */
    cpu_.set_nmi(ppu_.nmi_line());
    return tick;
}

m6502_tick_result_t Console::step_instruction() {
    Tick last = tick();

    while (last.result == M6502_TICK_PROGRESS) {
        last = tick();
    }
    return last.result;
}

}  // namespace qnes
