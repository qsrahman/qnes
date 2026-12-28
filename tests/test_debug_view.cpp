/* The debugger pane's text (frontend/debug_view.h): the registers line and the disassembly. */
#include <console.h>
#include <debug_view.h>

#include <array>
#include <cstdint>
#include <functional>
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

TEST(a_snapshot_has_the_registers_and_where_the_beam_is) {
    auto console = console_with_program();

    console->step_instruction();  // the reset sequence: 7 cycles, 21 dots
    const qnes::CpuSnapshot snapshot = qnes::cpu_snapshot(*console);

    CHECK(snapshot.pc == 0x8000 && snapshot.a == 0 && snapshot.x == 0 && snapshot.y == 0);
    CHECK(snapshot.sp == 0xFD && snapshot.p == 0x24);
    CHECK(snapshot.cycles == 7 && snapshot.scanline == 0 && snapshot.dot == 21);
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

TEST(only_memory_with_no_side_effect_is_editable) {
    CHECK(qnes::memory_editable(qnes::MemorySpace::cpu, 0x0000));
    CHECK(qnes::memory_editable(qnes::MemorySpace::cpu, 0x1FFF));
    CHECK(!qnes::memory_editable(qnes::MemorySpace::cpu, 0x2000));
    CHECK(!qnes::memory_editable(qnes::MemorySpace::cpu, 0x6000));
    CHECK(!qnes::memory_editable(qnes::MemorySpace::cpu, 0xFFFF));
    CHECK(qnes::memory_editable(qnes::MemorySpace::nametables, 0x2000));
    CHECK(qnes::memory_editable(qnes::MemorySpace::oam, 0xFF));
    return true;
}

TEST(the_hex_row_layout_says_where_each_byte_and_character_is) {
    const auto peek = [](std::uint16_t address) -> std::uint8_t {
        return static_cast<std::uint8_t>(address == 0xC003 ? 'Z' : 0xA0 + (address & 0x0F));
    };
    const std::string row = qnes::format_hex_row(peek, 0xC000);
    const qnes::HexRowLayout layout = qnes::hex_row_layout();

    CHECK(layout.byte.size() == 16);
    CHECK(row.substr(layout.byte[0], 2) == "A0");
    CHECK(row.substr(layout.byte[3], 2) == "5A");   // 'Z'
    CHECK(row.substr(layout.byte[8], 2) == "A8");   // the first byte of the second half
    CHECK(row.substr(layout.byte[15], 2) == "AF");
    CHECK(row[layout.ascii + 3] == 'Z');
    CHECK(row[layout.ascii - 1] == '|' && row.back() == '|');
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

TEST(the_flag_table_names_the_status_bits_the_pane_shows) {
    std::string letters;
    unsigned mask = 0;

    for (const qnes::FlagInfo& flag : qnes::cpu_flags) {
        letters += flag.letter;
        mask |= 1U << flag.bit;
    }
    CHECK(letters == "NVDIZC");
    CHECK(mask == 0xCF);  // everything but bits 5 and 4
    return true;
}

TEST(a_snapshot_keeps_the_unused_bit_set_and_b_clear) {
    auto console = console_with_program();

    console->step_instruction();
    m6502_registers_t regs = console->cpu().registers();

    regs.p = 0xFF;
    CHECK(console->cpu().set_registers(regs));
    CHECK(qnes::cpu_snapshot(*console).p == 0xEF);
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

TEST(a_trace_as_text_is_its_lines_oldest_first_each_ended_by_a_newline) {
    auto console = console_with_program();
    const TraceLog log = traced(*console, 16, 3);

    CHECK(log.text() == log.line(0) + "\n" + log.line(1) + "\n" + log.line(2) + "\n");
    CHECK(TraceLog(4).text().empty());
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

/* A tile whose rows are given, as 8 low-plane bytes then 8 high-plane bytes, at the given tile of
 * table 0; every other byte is 0. */
std::function<std::uint8_t(std::uint16_t)> chr_with_tile(unsigned tile, std::vector<std::uint8_t> bytes) {
    return [tile, bytes](std::uint16_t address) -> std::uint8_t {
        const unsigned offset = address - tile * 16U;

        return address < 0x1000 && offset < 16 ? bytes[offset] : 0;
    };
}

/* The low plane's bit is the pixel's bit 0, the high plane's its bit 1, and bit 7 is the left pixel. */
TEST(a_pattern_tile_has_its_planes_in_8_and_8_bytes_and_the_left_pixel_in_bit_7) {
    std::vector<std::uint8_t> bytes(16, 0);

    bytes[0] = 0x80;  // row 0: the low plane's leftmost pixel
    bytes[8] = 0x40;  // row 0: the high plane's second pixel
    bytes[3] = 0xFF;  // row 3: low plane everywhere
    bytes[11] = 0xFF;  // row 3: and the high plane
    const std::array<std::uint32_t, 4> colors = {0x000000, 0x111111, 0x222222, 0x333333};
    const auto image = qnes::pattern_table_image(chr_with_tile(0, bytes), 0, colors);

    CHECK(image.size() == 128 * 128);
    CHECK(image[0] == colors[1] && image[1] == colors[2] && image[2] == colors[0]);
    CHECK(image[3 * 128] == colors[3] && image[3 * 128 + 7] == colors[3] && image[3 * 128 + 8] == colors[0]);
    CHECK(image[128] == colors[0]);  // row 1 is empty
    return true;
}

/* 16 tiles to a row, and table 1 is the pattern space's second half. */
TEST(the_tiles_are_16_to_a_row_and_the_second_table_is_at_1000) {
    std::vector<std::uint8_t> bytes(16, 0);

    bytes[0] = 0x80;
    const std::array<std::uint32_t, 4> colors = {0x000000, 0xAAAAAA, 0x222222, 0x333333};
    const auto first = qnes::pattern_table_image(chr_with_tile(17, bytes), 0, colors);

    CHECK(first[8 * 128 + 8] == colors[1]);  // tile 17: column 1, row 1 of tiles
    CHECK(first[0] == colors[0]);
    const auto peek = [&](std::uint16_t address) -> std::uint8_t {
        return address == 0x1000 ? 0x80 : 0;  // table 1, tile 0
    };

    CHECK(qnes::pattern_table_image(peek, 1, colors)[0] == colors[1]);
    CHECK(qnes::pattern_table_image(peek, 0, colors)[0] == colors[0]);
    return true;
}

/* Entry 0 of each palette is the universal backdrop; 4-7 are the sprites'. */
TEST(a_palette_is_the_backdrop_and_three_entries_of_its_own) {
    std::array<std::uint8_t, 32> ram{};

    for (unsigned i = 0; i < 32; ++i) {
        ram[i] = static_cast<std::uint8_t>(i + 1);
    }
    const auto peek = [&](unsigned index) { return ram[index]; };
    const auto bg = qnes::palette_colors(peek, 1);
    const auto sprite = qnes::palette_colors(peek, 4);

    CHECK(bg[0] == qnes::rgb(1) && bg[1] == qnes::rgb(6) && bg[3] == qnes::rgb(8));
    CHECK(sprite[0] == qnes::rgb(1) && sprite[1] == qnes::rgb(18) && sprite[3] == qnes::rgb(20));
    return true;
}

/* A nametable memory of four 1 KB tables that are all zero, with the bytes set so far. */
struct Tables {
    std::array<std::uint8_t, 0x1000> bytes{};

    std::function<std::uint8_t(std::uint16_t)> peek() const {
        return [this](std::uint16_t address) { return bytes[address - 0x2000]; };
    }
};

/* Tile 1 is solid color 3; every other tile is empty (color 0). Table selects are 0x1000 apart. */
std::uint8_t solid_tile_1(std::uint16_t address) {
    const unsigned tile = (address & 0xFFF) / 16;

    return tile == 1 ? 0xFF : 0x00;
}

TEST(a_nametable_picture_has_the_four_tables_in_order_and_each_tile_in_its_pattern) {
    Tables tables;

    tables.bytes[0x000] = 1;              // $2000: the top left tile
    tables.bytes[0x400 + 32 * 5 + 7] = 1;  // $2400, row 5, column 7: the top right table
    tables.bytes[0x800 + 29 * 32 + 31] = 1;  // $2800, row 29, column 31: the bottom left
    tables.bytes[0xC00 + 29 * 32 + 31] = 1;  // $2C00: the last tile of the picture
    const auto palette = [](unsigned index) -> std::uint8_t { return static_cast<std::uint8_t>(index == 0 ? 0x0F : 0x30 + index); };
    const auto image = qnes::nametables_image(tables.peek(), solid_tile_1, palette, 0);
    const std::uint32_t backdrop = qnes::rgb(0x0F);
    const std::uint32_t solid = qnes::rgb(0x33);  // palette 0, color 3

    CHECK(image.size() == 512 * 480);
    CHECK(image[0] == solid && image[7 * 512 + 7] == solid && image[8] == backdrop);
    CHECK(image[(5 * 8) * 512 + 256 + 7 * 8] == solid);          // table $2400
    CHECK(image[(30 * 8 + 29 * 8) * 512 + 31 * 8] == solid);     // table $2800
    CHECK(image[(480 - 1) * 512 + 511] == solid);                // the last pixel is table $2C00's
    CHECK(image[256] == backdrop);
    return true;
}

/* An attribute byte gives a palette to each 2 by 2 tiles: bits 0-1 top left, 2-3 top right, 4-5
 * bottom left, 6-7 bottom right, one byte to 4 by 4 tiles. */
TEST(an_attribute_byte_gives_its_four_quadrants_their_palettes) {
    Tables tables;

    for (unsigned row = 0; row < 4; ++row) {
        for (unsigned column = 0; column < 4; ++column) {
            tables.bytes[row * 32 + column] = 1;  // the first 4 by 4 tiles, all solid
        }
    }
    tables.bytes[0x3C0] = 0xE4;  // quadrants 0, 1, 2, 3 (11 10 01 00 from the high bits)
    const auto palette = [](unsigned index) -> std::uint8_t { return static_cast<std::uint8_t>(index == 0 ? 0x0F : 0x10 + index); };
    const auto image = qnes::nametables_image(tables.peek(), solid_tile_1, palette, 0);
    // The solid color is entry 3 of the palette: index palette * 4 + 3, number 0x10 + that.
    const auto at = [&](unsigned tile_x, unsigned tile_y) { return image[tile_y * 8 * 512 + tile_x * 8]; };

    CHECK(at(0, 0) == qnes::rgb(0x13));  // top left: palette 0
    CHECK(at(2, 0) == qnes::rgb(0x17));  // top right: palette 1
    CHECK(at(0, 2) == qnes::rgb(0x1B));  // bottom left: palette 2
    CHECK(at(2, 2) == qnes::rgb(0x1F));  // bottom right: palette 3
    CHECK(at(1, 1) == qnes::rgb(0x13));  // the quadrant is 2 by 2 tiles
    return true;
}

TEST(the_pattern_table_of_the_picture_is_the_one_asked_for) {
    Tables tables;

    tables.bytes[0] = 1;
    const auto palette = [](unsigned index) -> std::uint8_t { return index == 0 ? 0x0F : 0x20; };
    const auto second = [](std::uint16_t address) -> std::uint8_t {
        return address >= 0x1000 && address < 0x1020 ? 0xFF : 0x00;  // table 1: tiles 0 and 1 solid
    };

    CHECK(qnes::nametables_image(tables.peek(), second, palette, 0)[0] == qnes::rgb(0x0F));
    CHECK(qnes::nametables_image(tables.peek(), second, palette, 1)[0] == qnes::rgb(0x20));
    return true;
}

/* t is `yyy NN YYYYY XXXXX`. */
TEST(the_scroll_window_comes_from_t_and_the_fine_x) {
    using qnes::scroll_position;

    CHECK(scroll_position(0, 0).x == 0 && scroll_position(0, 0).y == 0);
    CHECK(scroll_position(0x0005, 3).x == 5 * 8 + 3);                 // coarse X 5, fine X 3
    CHECK(scroll_position(0x0400, 0).x == 256);                       // the right table
    CHECK(scroll_position(0x0800, 0).y == 240);                       // the lower table
    CHECK(scroll_position(0x0060 | (5U << 12), 0).y == 3 * 8 + 5);   // coarse Y 3, fine Y 5
    CHECK(scroll_position(0x0400 | 31U, 7).x == (256 + 31 * 8 + 7) % 512);
    CHECK(scroll_position(0x03E0, 0).y == 31 * 8);                    // coarse Y 31 is below the 240: kept, wrapped
    CHECK(scroll_position(0x0800 | 0x03E0, 7).y == (240 + 248) % 480);
    return true;
}

TEST(a_tile_under_the_pointer_is_named_with_its_addresses_and_palette) {
    Tables tables;

    tables.bytes[0x400 + 32 * 5 + 7] = 0x3A;       // $2400 row 5 column 7
    tables.bytes[0x400 + 0x3C0 + 1 * 8 + 1] = 0x4C;  // its attribute byte, $23C0 + 9
    const std::string text = qnes::nametable_tile_text(tables.peek(), 256 + 7 * 8 + 3, 5 * 8 + 1);

    CHECK(text.find("$24A7") != std::string::npos);  // $2400 + 5 * 32 + 7
    CHECK(text.find("column 7 row 5") != std::string::npos);
    CHECK(text.find("tile $3A") != std::string::npos);
    CHECK(text.find("attribute $27C9 = $4C") != std::string::npos);  // $27C0 + 1 * 8 + 1
    CHECK(text.find("palette 3") != std::string::npos);  // quadrant bits 2-3 of $4C: 11
    CHECK(qnes::nametable_tile_text(tables.peek(), -1, 0).empty());
    CHECK(qnes::nametable_tile_text(tables.peek(), 512, 0).empty());
    return true;
}

/* Sprite memory: sprite i is bytes 4i to 4i + 3, Y, tile, attribute, X. */
struct Oam {
    std::array<std::uint8_t, 256> bytes{};

    Oam() {
        for (unsigned i = 0; i < 64; ++i) {
            bytes[i * 4] = 0xFF;  // every sprite hidden until set
        }
    }
    void set(unsigned index, std::uint8_t y, std::uint8_t tile, std::uint8_t attribute, std::uint8_t x) {
        bytes[index * 4] = y;
        bytes[index * 4 + 1] = tile;
        bytes[index * 4 + 2] = attribute;
        bytes[index * 4 + 3] = x;
    }
    std::function<std::uint8_t(unsigned)> peek() const {
        return [this](unsigned index) { return bytes[index]; };
    }
};

/* Patterns for the sprite tests: tile 2 of table 0 has only its top-left pixel (color 1) and its
 * bottom-right (color 2); tile 3 of table 0 is solid color 3; every tile of table 1 is solid color 3. */
std::uint8_t sprite_patterns(std::uint16_t address) {
    const unsigned table = address >> 12;
    const unsigned tile = (address & 0xFFF) / 16;
    const unsigned row = address & 7U;
    const bool high_plane = (address & 8U) != 0;

    if (table == 1) {
        return 0xFF;
    }
    if (tile == 2) {
        if (!high_plane && row == 0) {
            return 0x80;  // low plane: the top-left pixel, color 1
        }
        if (high_plane && row == 7) {
            return 0x01;  // high plane: the bottom-right pixel, color 2
        }
        return 0;
    }
    return tile == 3 ? 0xFF : 0x00;
}

const auto sprite_palette = [](unsigned index) -> std::uint8_t {
    return static_cast<std::uint8_t>(index == 0 ? 0x0F : 0x10 + index);  // color numbers that name their entry
};

TEST(a_sprite_is_drawn_in_its_palette_with_transparent_pixels_grey) {
    Oam oam;

    oam.set(0, 20, 2, 0x01, 40);  // palette 1 of the sprites: palette 5
    const auto image = qnes::sprite_sheet_image(oam.peek(), sprite_patterns, sprite_palette, 0x00);

    CHECK(image.size() == 64 * 64);
    CHECK(image[0] == qnes::rgb(0x10 + 5 * 4 + 1));          // top left: color 1
    CHECK(image[7 * 64 + 7] == qnes::rgb(0x10 + 5 * 4 + 2));  // bottom right: color 2
    CHECK(image[1] == qnes::sprite_transparent);
    return true;
}

TEST(the_flips_turn_the_sprite_across_and_down) {
    Oam oam;

    oam.set(0, 20, 2, 0x40, 0);  // flipped across
    oam.set(1, 20, 2, 0x80, 0);  // flipped down
    oam.set(2, 20, 2, 0xC0, 0);  // both
    const auto image = qnes::sprite_sheet_image(oam.peek(), sprite_patterns, sprite_palette, 0x00);
    const auto at = [&](unsigned sprite, unsigned x, unsigned y) {
        return image[((sprite / 8) * 8 + y) * 64 + (sprite % 8) * 8 + x];
    };
    const std::uint32_t one = qnes::rgb(0x10 + 4 * 4 + 1);
    const std::uint32_t two = qnes::rgb(0x10 + 4 * 4 + 2);

    CHECK(at(0, 7, 0) == one && at(0, 0, 7) == two);
    CHECK(at(1, 0, 7) == one && at(1, 7, 0) == two);
    CHECK(at(2, 7, 7) == one && at(2, 0, 0) == two);
    return true;
}

/* With 8 by 16 sprites the tile's bit 0 picks the table and the sprite is the even tile over the next. */
TEST(a_tall_sprite_is_two_tiles_and_its_tile_bit_0_picks_the_table) {
    Oam oam;

    oam.set(0, 20, 2, 0x00, 0);  // tiles 2 and 3 of table 0
    oam.set(1, 20, 3, 0x00, 0);  // odd tile: table 1, tiles 2 and 3 (both solid there)
    const auto image = qnes::sprite_sheet_image(oam.peek(), sprite_patterns, sprite_palette, 0x20);
    const unsigned width = 64;

    CHECK(image.size() == 64 * 128);
    CHECK(image[0] == qnes::rgb(0x10 + 4 * 4 + 1));                   // tile 2's top left
    CHECK(image[8 * width + 3] == qnes::rgb(0x10 + 4 * 4 + 3));        // tile 3, below, is solid
    CHECK(image[0 * width + 8] == qnes::rgb(0x10 + 4 * 4 + 3));        // sprite 1, from table 1
    CHECK(image[15 * width + 15] == qnes::rgb(0x10 + 4 * 4 + 3));
    // Flipped down, the lower tile comes first.
    Oam flipped;

    flipped.set(0, 20, 2, 0x80, 0);
    const auto down = qnes::sprite_sheet_image(flipped.peek(), sprite_patterns, sprite_palette, 0x20);

    CHECK(down[0] == qnes::rgb(0x10 + 4 * 4 + 3));  // tile 3's row 7 on top
    CHECK(down[8 * width + 7] == qnes::rgb(0x10 + 4 * 4 + 2));  // tile 2's row 7, now in the middle
    CHECK(down[15 * width + 0] == qnes::rgb(0x10 + 4 * 4 + 1));  // tile 2's row 0 at the bottom
    return true;
}

TEST(the_small_sprites_pattern_table_is_the_one_bit_3_of_ctrl_picks) {
    Oam oam;

    oam.set(0, 20, 0, 0x00, 0);  // tile 0: empty in table 0, solid in table 1
    const auto low = qnes::sprite_sheet_image(oam.peek(), sprite_patterns, sprite_palette, 0x00);
    const auto high = qnes::sprite_sheet_image(oam.peek(), sprite_patterns, sprite_palette, 0x08);

    CHECK(low[0] == qnes::sprite_transparent);
    CHECK(high[0] == qnes::rgb(0x10 + 4 * 4 + 3));
    return true;
}

TEST(a_sprite_at_ef_or_below_is_hidden_and_drawn_dimmed) {
    Oam oam;

    oam.set(0, 0xEE, 3, 0x00, 0);  // the last Y with a visible row
    oam.set(1, 0xEF, 3, 0x00, 0);
    CHECK(!qnes::sprite_info(oam.peek(), 0).hidden() && qnes::sprite_info(oam.peek(), 1).hidden());
    const auto image = qnes::sprite_sheet_image(oam.peek(), sprite_patterns, sprite_palette, 0x00);
    const std::uint32_t shown = qnes::rgb(0x10 + 4 * 4 + 3);
    const std::uint32_t dim = image[8];

    CHECK(image[0] == shown);
    CHECK(dim != shown);
    CHECK(((dim >> 16) & 0xFF) == ((shown >> 16) & 0xFF) / 3);
    CHECK(((dim >> 8) & 0xFF) == ((shown >> 8) & 0xFF) / 3);
    CHECK((dim & 0xFF) == (shown & 0xFF) / 3);
    return true;
}

TEST(a_sprite_is_named_with_its_place_tile_palette_and_flags) {
    Oam oam;

    oam.set(5, 100, 0x3A, 0xE2, 77);
    const std::string text = qnes::sprite_text(oam.peek(), 5);

    CHECK(text.find("Sprite 5 at $14") != std::string::npos);
    CHECK(text.find("x 77, y 100") != std::string::npos);
    CHECK(text.find("tile $3A") != std::string::npos && text.find("palette 2") != std::string::npos);
    CHECK(text.find("behind the background") != std::string::npos);
    CHECK(text.find("flipped across") != std::string::npos && text.find("flipped down") != std::string::npos);
    CHECK(text.find("hidden") == std::string::npos);
    CHECK(qnes::sprite_text(Oam{}.peek(), 0).find("(hidden)") != std::string::npos);
    return true;
}

}  // namespace
