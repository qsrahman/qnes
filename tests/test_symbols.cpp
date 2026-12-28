/* Labels for addresses (frontend/symbols.h) and how the debugger's text uses them. */
#include <debug_view.h>
#include <symbols.h>

#include <string>

#include "test_common.h"

namespace {

using qnes::SymbolTable;

TEST(a_mesen_label_file_gives_names_to_ram_and_cpu_addresses) {
    SymbolTable table;
    const auto loaded = table.load_mlb(
        "R:700:Buffer\n"
        "G:2002:PPUSTATUS:Vblank flag in bit 7\n"
        "G:$C000:Reset\r\n"
        "R:200-2FF:ShadowOam\n");

    CHECK(loaded.kept == 4 && loaded.skipped == 0 && table.size() == 4);
    CHECK(table.find("Buffer") == 0x700);
    CHECK(table.find("PPUSTATUS") == 0x2002);
    CHECK(table.find("Reset") == 0xC000);
    CHECK(table.find("ShadowOam") == 0x200);
    CHECK(!table.find("Missing"));
    CHECK(table.label_at(0x2002)->comment == "Vblank flag in bit 7");
    return true;
}

TEST(labels_in_the_rom_or_in_other_memory_are_counted_but_not_placed) {
    SymbolTable table;
    const auto loaded = table.load_mlb(
        "P:38A00:AnotherLabel:And a multi-line\\ncomment\n"  // an offset into PRG ROM
        "S:10:Saved\n"
        "W:10:Worked\n"
        "G:C000:Kept\n"
        "\n"
        "garbage\n"
        "G:10000:TooHigh\n"
        "G:C000-BFFF:Backwards\n"
        "G:C000:\n"
        "R:900:PastRam\n");

    CHECK(loaded.kept == 1);
    CHECK(loaded.skipped == 8);  // the blank line is not a label and is not counted
    CHECK(table.size() == 1 && table.find("Kept") == 0xC000);
    return true;
}

TEST(a_comment_keeps_its_line_breaks) {
    SymbolTable table;

    table.load_mlb("G:8000:Start:one\\ntwo\n");
    CHECK(table.label_at(0x8000)->comment == "one\ntwo");
    return true;
}

TEST(an_address_is_named_by_its_label_or_by_a_range_and_an_offset) {
    SymbolTable table;

    table.load_mlb("G:2000-2007:PPU\nG:2002:PPUSTATUS\nG:C000:Reset\n");
    CHECK(table.name_of(0xC000) == "Reset");
    CHECK(table.name_of(0x2002) == "PPUSTATUS");  // the label that starts closest
    CHECK(table.name_of(0x2005) == "PPU+5");
    CHECK(table.name_of(0x2003) == "PPU+3");  // PPUSTATUS is one byte
    CHECK(table.name_of(0xC001).empty());
    CHECK(table.label_at(0x2005) == nullptr && table.label_at(0x2000)->name == "PPU");
    return true;
}

TEST(a_second_label_of_the_same_name_replaces_the_first) {
    SymbolTable table;

    table.load_mlb("G:8000:Loop\nG:8100:Loop\n");
    CHECK(table.size() == 1 && table.find("Loop") == 0x8100);
    table.clear();
    CHECK(table.empty() && !table.find("Loop"));
    return true;
}

TEST(an_address_field_takes_a_label_or_hex) {
    SymbolTable table;

    table.load_mlb("G:C000:Reset\nG:2000-2007:PPU\n");
    CHECK(qnes::parse_address("Reset", &table) == 0xC000);
    CHECK(qnes::parse_address("  Reset ", &table) == 0xC000);
    CHECK(qnes::parse_address("$C123", &table) == 0xC123);
    CHECK(!qnes::parse_address("Nope", &table));
    CHECK(!qnes::parse_address("Reset"));  // without a table it is not hex
    const auto range = qnes::parse_range("PPU-$2007", &table);

    CHECK(range && range->first == 0x2000 && range->second == 0x2007);
    return true;
}

TEST(a_label_wins_over_hex_of_the_same_spelling) {
    SymbolTable table;

    table.load_mlb("G:8000:ABC\n");
    CHECK(qnes::parse_address("ABC", &table) == 0x8000);  // not $0ABC
    CHECK(qnes::parse_address("$ABC", &table) == 0x0ABC);
    return true;
}

TEST(instruction_text_has_its_addresses_named_but_not_its_immediates) {
    SymbolTable table;

    table.load_mlb("G:2002:PPUSTATUS\nG:0010:Temp\nG:C000:Reset\nG:2000-2007:PPU\n");
    CHECK(qnes::name_addresses("LDA $2002", table) == "LDA PPUSTATUS");
    CHECK(qnes::name_addresses("STA $2002,X", table) == "STA PPUSTATUS,X");
    CHECK(qnes::name_addresses("LDA ($10),Y", table) == "LDA (Temp),Y");
    CHECK(qnes::name_addresses("LDA $10", table) == "LDA Temp");
    CHECK(qnes::name_addresses("LDA #$10", table) == "LDA #$10");  // a value, not the address $10
    CHECK(qnes::name_addresses("JMP $C000", table) == "JMP Reset");
    CHECK(qnes::name_addresses("STA $2005", table) == "STA PPU+5");
    CHECK(qnes::name_addresses("LDA $0300", table) == "LDA $0300");  // no label: as it was
    CHECK(qnes::name_addresses("BNE $C000", table) == "BNE Reset");
    CHECK(qnes::name_addresses("NOP", table) == "NOP");
    return true;
}

/* The names go into what the library's disassembler writes, not into a text made up here. */
TEST(the_librarys_own_listing_is_named_branch_targets_included) {
    SymbolTable table;

    table.load_mlb("G:8000:Loop\nG:2002:PPUSTATUS\n");
    const std::uint8_t program[] = {0xAD, 0x02, 0x20, 0xD0, 0xFB};  // LDA $2002; BNE $8000
    const auto lines = qnes::detail::disassemble_via(
        [&](std::uint16_t address) -> std::uint8_t { return address >= 0x8000 && address < 0x8005 ? program[address - 0x8000] : 0; },
        0x8000, 2);

    CHECK(lines.size() == 2);
    CHECK(qnes::name_addresses(lines[0].text, table) == "LDA PPUSTATUS");
    CHECK(qnes::name_addresses(lines[1].text, table) == "BNE Loop");
    return true;
}

}  // namespace
