/* The debugger pane's text (frontend/debug_view.h): the registers line and the disassembly. */
#include <console.h>
#include <debug_view.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "test_common.h"

namespace {

using qnes::Console;
using qnes::DisassembledLine;

/* LDA #$12; STA $0200,X; JMP ($8010); then NOPs. */
std::unique_ptr<Console> console_with_program() {
    auto nrom = board({0xA9, 0x12, 0x9D, 0x00, 0x02, 0x6C, 0x10, 0x80});

    return nrom ? std::make_unique<Console>(std::move(nrom)) : nullptr;
}

TEST(the_registers_line_shows_the_cpu_and_where_the_beam_is) {
    auto console = console_with_program();

    console->step_instruction();  // the reset sequence: 7 cycles, 21 dots
    CHECK(qnes::format_registers(*console) ==
          "PC:8000 A:00 X:00 Y:00 SP:FD P:24 nv-dIzc CYC:7 PPU:0,21");
    return true;
}

TEST(the_flags_are_upper_case_when_set) {
    auto console = console_with_program();

    console->step_instruction();
    m6502_registers_t regs = console->cpu().registers();

    regs.p = 0xFF;  // the snapshot keeps U set and B clear
    CHECK(console->cpu().set_registers(regs));
    const std::string line = qnes::format_registers(*console);

    CHECK(line.find("NV-DIZC") != std::string::npos);
    return true;
}

TEST(the_cpu_is_between_instructions_only_at_a_boundary) {
    auto console = console_with_program();

    console->step_instruction();
    CHECK(qnes::between_instructions(*console));
    console->tick();  // the first cycle of LDA #$12
    CHECK(!qnes::between_instructions(*console));
    console->step_instruction();
    CHECK(qnes::between_instructions(*console));
    CHECK(console->cpu().registers().a == 0x12);  // asking changed nothing
    return true;
}

TEST(the_disassembly_lists_instructions_from_the_address_with_their_lengths) {
    auto console = console_with_program();
    const std::vector<DisassembledLine> lines = qnes::disassemble(console->bus(), 0x8000, 4);

    CHECK(lines.size() == 4);
    CHECK(lines[0].address == 0x8000 && lines[0].length == 2 && lines[0].text == "LDA #$12");
    CHECK(lines[1].address == 0x8002 && lines[1].length == 3 && lines[1].text == "STA $0200,X");
    CHECK(lines[2].address == 0x8005 && lines[2].length == 3 && lines[2].text == "JMP ($8010)");
    CHECK(lines[3].address == 0x8008 && lines[3].length == 1 && lines[3].text == "NOP");
    return true;
}

TEST(disassembling_reads_without_side_effects_and_does_not_move_the_console) {
    auto console = console_with_program();
    const std::uint64_t cycles = console->cpu_cycles();

    /* $2002 and $4015 are registers a read would change. */
    const auto lines = qnes::disassemble(console->bus(), 0x2002, 3);

    CHECK(lines.size() == 3);
    CHECK(console->cpu_cycles() == cycles);
    CHECK(console->ppu().scanline() == 0 && console->ppu().dot() == 0);
    return true;
}

TEST(an_instruction_at_the_end_of_memory_wraps_to_zero) {
    auto console = console_with_program();
    const auto lines = qnes::disassemble(console->bus(), 0xFFFF, 2);

    CHECK(lines.size() == 2);
    CHECK(lines[1].address == static_cast<std::uint16_t>(0xFFFF + lines[0].length));
    return true;
}

}  // namespace
