/* The console: one master clock for the CPU and the PPU's dots. */
#include <console.h>

#include <cstdint>
#include <memory>

#include "test_common.h"

namespace {

using qnes::Console;

std::unique_ptr<Console> console_with(const std::vector<std::uint8_t>& program) {
    auto nrom = board(program);

    return nrom ? std::make_unique<Console>(std::move(nrom)) : nullptr;
}

/* The dots are three per CPU cycle: after every tick, whatever the CPU is doing. */
bool every_cpu_cycle_brings_three_dots() {
    auto console = console_with({0xA9, 0x01, 0x8D, 0x00, 0x02, 0x4C, 0x05, 0x80});
    // LDA #$01, STA $0200, JMP $8005

    CHECK(console != nullptr);
    CHECK(console->cpu_cycles() == 0 && console->ppu_dots() == 0);
    console->reset();
    for (int i = 1; i <= 500; ++i) {
        const qnes::Tick tick = console->tick();

        CHECK(tick.cycle.cycle == static_cast<std::uint64_t>(i));
        CHECK(console->cpu_cycles() == static_cast<std::uint64_t>(i));
        CHECK(console->ppu_dots() == 3 * static_cast<std::uint64_t>(i));
    }
    return true;
}

/* Reset is seven cycles, the same 21 dots at which the nestest log's first line sits. */
bool a_known_program_is_counted_instruction_by_instruction() {
    auto console = console_with({0xA9, 0x01, 0x8D, 0x00, 0x02, 0x4C, 0x05, 0x80});

    CHECK(console != nullptr);
    console->reset();
    CHECK(console->step_instruction() == M6502_TICK_RESET_COMPLETE);
    CHECK(console->cpu_cycles() == 7 && console->ppu_dots() == 21);
    CHECK(console->cpu().registers().pc == 0x8000);

    CHECK(console->step_instruction() == M6502_TICK_INSTRUCTION_COMPLETE);  // LDA #$01: 2
    CHECK(console->cpu_cycles() == 9 && console->ppu_dots() == 27);
    CHECK(console->cpu().registers().a == 0x01);

    CHECK(console->step_instruction() == M6502_TICK_INSTRUCTION_COMPLETE);  // STA $0200: 4
    CHECK(console->cpu_cycles() == 13 && console->ppu_dots() == 39);
    CHECK(console->bus().read(0x0200, qnes::Access::data) == 0x01);

    CHECK(console->step_instruction() == M6502_TICK_INSTRUCTION_COMPLETE);  // JMP $8005: 3
    CHECK(console->cpu_cycles() == 16 && console->ppu_dots() == 48);
    CHECK(console->cpu().registers().pc == 0x8005);
    return true;
}

/* A reset in the middle of the run costs its seven cycles and the dots, and the clock goes on. */
bool a_later_reset_does_not_restart_the_clock() {
    auto console = console_with({0xEA});

    CHECK(console != nullptr);
    console->reset();
    (void)console->step_instruction();
    for (int i = 0; i < 10; ++i) {
        (void)console->tick();
    }
    CHECK(console->cpu_cycles() == 17 && console->ppu_dots() == 51);
    console->reset();
    CHECK(console->step_instruction() == M6502_TICK_RESET_COMPLETE);
    CHECK(console->cpu_cycles() == 24 && console->ppu_dots() == 72);
    return true;
}

}  // namespace

bool test_console() {
    return every_cpu_cycle_brings_three_dots() &&
           a_known_program_is_counted_instruction_by_instruction() &&
           a_later_reset_does_not_restart_the_clock();
}
