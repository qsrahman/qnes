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
using qnes::TraceLog;
using qnes::WatchKind;
using qnes::Watchpoint;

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

TEST(a_hex_row_has_the_address_the_bytes_in_two_halves_and_the_characters) {
    const auto peek = [](std::uint16_t address) -> std::uint8_t {
        return static_cast<std::uint8_t>(address < 0xC004 ? "LDA "[address - 0xC000] : address);
    };

    CHECK(qnes::format_hex_row(peek, 0xC000) ==
          "C000  4C 44 41 20 04 05 06 07  08 09 0A 0B 0C 0D 0E 0F  |LDA ............|");
    CHECK(qnes::format_hex_row(peek, 0xC000, 8) == "C000  4C 44 41 20  04 05 06 07  |LDA ....|");
    return true;
}

TEST(a_hex_row_wraps_at_the_top_of_the_address_space) {
    const auto peek = [](std::uint16_t address) -> std::uint8_t {
        return address == 0 ? 0x41 : 0xFF;
    };

    CHECK(qnes::format_hex_row(peek, 0xFFFE, 4) == "FFFE  FF FF  41 FF  |..A.|");
    return true;
}

TEST(each_memory_space_has_its_first_address_and_size) {
    CHECK(qnes::space_extent(qnes::MemorySpace::cpu).size == 0x10000u);
    CHECK(qnes::space_extent(qnes::MemorySpace::nametables).first == 0x2000);
    CHECK(qnes::space_extent(qnes::MemorySpace::nametables).size == 0x1000u);
    CHECK(qnes::space_extent(qnes::MemorySpace::oam).size == 0x100u);
    return true;
}

TEST(the_registers_line_is_the_cpu_part_and_the_position_part) {
    auto console = console_with_program();

    console->step_instruction();
    CHECK(qnes::format_cpu(*console) == "PC:8000 A:00 X:00 Y:00 SP:FD P:24 nv-dIzc");
    CHECK(qnes::format_position(*console) == "CYC:7 PPU:0,21");
    CHECK(qnes::format_registers(*console) ==
          qnes::format_cpu(*console) + " " + qnes::format_position(*console));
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

TEST(an_address_is_hex_with_or_without_a_prefix) {
    CHECK(qnes::parse_address("C000") == 0xC000);
    CHECK(qnes::parse_address("$c000") == 0xC000);
    CHECK(qnes::parse_address("0x2002") == 0x2002);
    CHECK(qnes::parse_address("  $FFFF ") == 0xFFFF);
    CHECK(qnes::parse_address("0") == 0);
    CHECK(!qnes::parse_address(""));
    CHECK(!qnes::parse_address("$"));
    CHECK(!qnes::parse_address("10000"));  // past 16 bits
    CHECK(!qnes::parse_address("12G4"));
    CHECK(!qnes::parse_address("-1"));
    CHECK(!qnes::parse_address("$2000-$2007"));  // a range is parse_range's
    return true;
}

TEST(a_range_is_one_address_or_two_joined_by_a_dash) {
    const auto one = qnes::parse_range("$4014");
    const auto many = qnes::parse_range("$2000 - $2007");

    CHECK(one && one->first == 0x4014 && one->second == 0x4014);
    CHECK(many && many->first == 0x2000 && many->second == 0x2007);
    CHECK(!qnes::parse_range("$2007-$2000"));  // backwards
    CHECK(!qnes::parse_range("$2000-"));
    CHECK(!qnes::parse_range("-$2000"));
    CHECK(!qnes::parse_range("$2000-$2001-$2002"));
    CHECK(!qnes::parse_range("$2000-zz"));
    return true;
}

TEST(a_watchpoint_reads_as_its_kind_and_range) {
    CHECK(qnes::format_watchpoint({0x2002, 0x2002, WatchKind::read}) == "R $2002");
    CHECK(qnes::format_watchpoint({0x2000, 0x2007, WatchKind::write}) == "W $2000-$2007");
    CHECK(qnes::format_watchpoint({0x0000, 0x00FF, WatchKind::access}) == "RW $0000-$00FF");
    return true;
}

/* Records every instruction the console runs for `steps` instructions, from the reset. */
TraceLog traced(Console& console, std::size_t capacity, unsigned steps) {
    TraceLog log(capacity);
    qnes::Debugger debugger(console);

    debugger.set_trace([&](const qnes::CycleEvent& event) { log.record(console, event); });
    for (unsigned i = 0; i < steps; ++i) {
        console.step_instruction();
    }
    return log;
}

TEST(a_trace_line_is_the_state_before_each_instruction_in_the_nestest_form) {
    auto console = console_with_program();
    const TraceLog log = traced(*console, 16, 3);  // the reset, LDA, STA

    CHECK(log.size() == 3);
    CHECK(log.line(0) == "8000  A9 12     LDA #$12     A:00 X:00 Y:00 P:24 SP:FD PPU:  0, 21 CYC:7");
    CHECK(log.line(1) == "8002  9D 00 02  STA $0200,X  A:12 X:00 Y:00 P:24 SP:FD PPU:  0, 27 CYC:9");
    CHECK(log.line(2) == "8005  6C 10 80  JMP ($8010)  A:12 X:00 Y:00 P:24 SP:FD PPU:  0, 42 CYC:14");
    return true;
}

TEST(a_full_trace_drops_its_oldest_lines_and_stays_in_order) {
    auto console = console_with_program();
    const TraceLog log = traced(*console, 2, 3);

    CHECK(log.size() == 2);
    CHECK(log.line(0).compare(0, 4, "8002") == 0);
    CHECK(log.line(1).compare(0, 4, "8005") == 0);
    return true;
}

TEST(a_trace_has_one_line_per_instruction_not_per_cycle) {
    auto console = console_with_program();
    TraceLog log(64);
    qnes::Debugger debugger(*console);

    debugger.set_trace([&](const qnes::CycleEvent& event) { log.record(*console, event); });
    for (unsigned i = 0; i < 30; ++i) {
        console->tick();
    }
    /* The 7 reset cycles end one line, then LDA (2), STA (5), JMP (5), and the JMP's target. */
    CHECK(log.size() >= 3 && log.size() < 30);
    CHECK(log.line(0).compare(0, 4, "8000") == 0);
    return true;
}

TEST(clearing_a_trace_empties_it) {
    auto console = console_with_program();
    TraceLog log = traced(*console, 8, 2);

    CHECK(log.size() == 2);
    log.clear();
    CHECK(log.size() == 0);
    return true;
}

}  // namespace
