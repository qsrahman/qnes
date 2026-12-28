#ifndef QNES_FRONTEND_DEBUG_VIEW_H
#define QNES_FRONTEND_DEBUG_VIEW_H

#include <console.h>
#include <cpu_bus.h>
#include <debugger.h>
#include <m6502.h>
#include <palette.h>

#include "symbols.h"

#include <array>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace qnes {

/* One instruction as the debugger pane lists it. */
struct DisassembledLine {
    std::uint16_t address;
    std::uint8_t length;  // bytes, so the next line is at address + length
    std::string text;     // "LDA ($10),Y"; undocumented opcodes start with '*'
};

/*
 * The CPU's registers and where the console is in time, as numbers, for the pane to lay out and to
 * compare with the last time it looked. `p` is the library's status byte (bit 5 set, bit 4, B,
 * clear: B is no flag of the register); `cycles` is those run, and the beam is at `scanline`
 * and `dot`.
 */
struct CpuSnapshot {
    std::uint16_t pc = 0;
    std::uint8_t a = 0;
    std::uint8_t x = 0;
    std::uint8_t y = 0;
    std::uint8_t sp = 0;
    std::uint8_t p = 0;
    std::uint64_t cycles = 0;
    unsigned scanline = 0;
    unsigned dot = 0;
};

inline CpuSnapshot cpu_snapshot(Console& console) {
    const m6502_registers_t regs = console.cpu().registers();

    return {regs.pc, regs.a, regs.x, regs.y, regs.sp, regs.p,
            console.cpu_cycles(), console.ppu().scanline(), console.ppu().dot()};
}

/* The status register's flags the pane shows, left to right as the register is written: bit 5 (always
 * set) and bit 4 (B) are no flags, and D is there though the 2A03 ignores it. */
struct FlagInfo {
    char letter;
    unsigned bit;
    const char* name;
};

inline constexpr FlagInfo cpu_flags[] = {{'N', 7, "Negative"},
                                         {'V', 6, "Overflow"},
                                         {'D', 3, "Decimal (has no effect on the 2A03)"},
                                         {'I', 2, "Interrupt disable"},
                                         {'Z', 1, "Zero"},
                                         {'C', 0, "Carry"}};

namespace detail {
inline std::string_view trim(std::string_view text) {
    while (!text.empty() && text.front() == ' ') {
        text.remove_prefix(1);
    }
    while (!text.empty() && text.back() == ' ') {
        text.remove_suffix(1);
    }
    return text;
}

}  // namespace detail

/* The address a user typed: a label of `symbols` if there is one by that name, else hex, optionally
 * after `$` or `0x`, no more than 16 bits. */
inline std::optional<std::uint16_t> parse_address(std::string_view text, const SymbolTable* symbols = nullptr) {
    text = detail::trim(text);
    if (symbols != nullptr) {
        if (const auto labelled = symbols->find(text)) {
            return labelled;
        }
    }
    if (!text.empty() && text.front() == '$') {
        text.remove_prefix(1);
    } else if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        text.remove_prefix(2);
    }
    unsigned value = 0;
    const char* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value, 16);

    if (text.empty() || result.ec != std::errc() || result.ptr != end || value > 0xFFFF) {
        return std::nullopt;
    }
    return static_cast<std::uint16_t>(value);
}

/* One address, or two joined by a dash with the first not after the second: first and last. */
inline std::optional<std::pair<std::uint16_t, std::uint16_t>> parse_range(std::string_view text,
                                                                          const SymbolTable* symbols = nullptr) {
    const std::size_t dash = text.find('-');
    const auto first = parse_address(text.substr(0, dash), symbols);

    if (!first) {
        return std::nullopt;
    }
    if (dash == std::string_view::npos) {
        return std::make_pair(*first, *first);
    }
    const auto last = parse_address(text.substr(dash + 1), symbols);

    if (!last || *last < *first) {
        return std::nullopt;
    }
    return std::make_pair(*first, *last);
}

/* "R $2002", "W $2000-$2007" or "RW $0000-$00FF". */
inline std::string format_watchpoint(const Watchpoint& watch) {
    const char* kind = watch.kind == WatchKind::read ? "R" : watch.kind == WatchKind::write ? "W" : "RW";
    char text[32];

    if (watch.first == watch.last) {
        std::snprintf(text, sizeof text, "%s $%04X", kind, watch.first);
    } else {
        std::snprintf(text, sizeof text, "%s $%04X-$%04X", kind, watch.first, watch.last);
    }
    return text;
}

/* An instruction's text with the addresses in it named by `symbols`: `LDA $2002,X` becomes
 * `LDA PPUSTATUS,X`, and inside a labelled range `name+4`. A `$` and 2 or 4 hex digits is an address
 * unless it follows `#` (an immediate value is no address). */
inline std::string name_addresses(const std::string& text, const SymbolTable& symbols) {
    std::string out;

    for (std::size_t i = 0; i < text.size();) {
        if (text[i] == '$' && (i == 0 || text[i - 1] != '#')) {
            std::size_t digits = 0;

            while (i + 1 + digits < text.size() && std::isxdigit(static_cast<unsigned char>(text[i + 1 + digits]))) {
                ++digits;
            }
            if (digits == 2 || digits == 4) {
                const auto address = parse_address(std::string_view(text).substr(i, 1 + digits));
                const std::string name = address ? symbols.name_of(*address) : std::string();

                if (!name.empty()) {
                    out += name;
                    i += 1 + digits;
                    continue;
                }
            }
        }
        out += text[i++];
    }
    return out;
}

/* Whether the CPU is at the start of an instruction, where PC is the address of one: a game that
 * stops at the end of a frame or on a watchpoint usually is not, and a listing from PC is then
 * not what runs next. The library lets the registers be set only between instructions, which this
 * asks of it with the values they have. */
inline bool between_instructions(Console& console) {
    return console.cpu().set_registers(console.cpu().registers());
}

namespace detail {

using PeekFunction = std::function<std::uint8_t(std::uint16_t)>;

inline std::uint8_t peek_thunk(void* context, std::uint16_t address) {
    return (*static_cast<PeekFunction*>(context))(address);
}
inline std::uint8_t read_unused(void*, std::uint16_t, m6502_access_kind_t) { return 0; }
inline void write_unused(void*, std::uint16_t, std::uint8_t, m6502_access_kind_t) {}

/* The listing over any memory that can be peeked: the library's disassembler wants a CPU with a
 * peek callback, so one is made over `peek`, which never ticks. */
inline std::vector<DisassembledLine> disassemble_via(PeekFunction peek, std::uint16_t from,
                                                     unsigned count) {
    std::vector<DisassembledLine> lines;
    m6502_t cpu{};
    m6502_bus_t c_bus{};

    c_bus.context = &peek;
    c_bus.read = &read_unused;
    c_bus.write = &write_unused;
    c_bus.peek = &peek_thunk;
    if (m6502_init(&cpu, &c_bus, nullptr) != M6502_OK) {
        return lines;
    }
    std::uint16_t address = from;

    for (unsigned i = 0; i < count; ++i) {
        char text[M6502_DISASSEMBLY_SIZE];
        std::uint8_t length = 0;

        if (m6502_disassemble(&cpu, address, text, sizeof text, &length) != M6502_OK) {
            break;
        }
        lines.push_back({address, length, text});
        address = static_cast<std::uint16_t>(address + length);
    }
    return lines;
}

}  // namespace detail

/*
 * `count` instructions from `from`, read through the bus's `peek` (no register is changed by it), so
 * it can be called while the console is stopped or running; the console's own CPU is not touched.
 * An address past `$FFFF` wraps to 0.
 */
inline std::vector<DisassembledLine> disassemble(CpuBus& bus, std::uint16_t from, unsigned count) {
    return detail::disassemble_via([&bus](std::uint16_t address) { return bus.peek(address); }, from,
                                   count);
}

/* The memories the Memory tab can show: the CPU's address space, the four nametables, and sprite
 * memory. Each is a run of addresses that `peek` is asked about: the CPU's are the bus's, the
 * nametables' are $2000-$2FFF, and sprite memory's are $00-$FF. */
enum class MemorySpace { cpu, nametables, oam };

struct SpaceExtent {
    std::uint16_t first;
    unsigned size;  // in bytes
};

inline SpaceExtent space_extent(MemorySpace space) {
    switch (space) {
    case MemorySpace::cpu:
        return {0x0000, 0x10000};
    case MemorySpace::nametables:
        return {0x2000, 0x1000};
    case MemorySpace::oam:
        break;
    }
    return {0x0000, 0x100};
}

/* Whether the Memory tab may set the byte: the CPU's internal RAM, the nametables and sprite memory
 * have no effect beyond the value, while a write to a register or the cartridge is a write, not a
 * poke (`CpuBus::poke`, `Ppu::poke_nametable`, `Ppu::poke_oam`). */
inline bool memory_editable(MemorySpace space, std::uint16_t address) {
    return space != MemorySpace::cpu || address < 0x2000;
}

/*
 * The graphics viewer's pictures. A pattern table is 256 tiles of 8 by 8 pixels, shown as 16 by 16
 * tiles (128 by 128 pixels): a tile is 16 bytes, the low bit of each pixel in the first 8 and the
 * high bit in the next 8, the leftmost pixel in bit 7 (https://www.nesdev.org/wiki/PPU_pattern_tables).
 * A pixel's 2 bits pick one of the 4 colors of a palette; the picture is 0x00RRGGBB, row by row.
 */
constexpr unsigned pattern_table_pixels = 128;

/* The 4 colors of palette `which`: 0-3 are the background's, 4-7 the sprites'. Entry 0 of each is the
 * universal backdrop. `peek_palette` takes an index of the palette RAM, 0-31, and each color
 * is the PPU's color number (no emphasis), turned to RGB with `rgb`. */
inline std::array<std::uint32_t, 4> palette_colors(
    const std::function<std::uint8_t(unsigned)>& peek_palette, unsigned which) {
    std::array<std::uint32_t, 4> colors{};

    colors[0] = rgb(peek_palette(0) & 0x3FU);
    for (unsigned i = 1; i < 4; ++i) {
        colors[i] = rgb(peek_palette(which * 4 + i) & 0x3FU);
    }
    return colors;
}

/* Table 0 ($0000) or 1 ($1000), drawn in the given 4 colors. */
inline std::vector<std::uint32_t> pattern_table_image(
    const std::function<std::uint8_t(std::uint16_t)>& peek_pattern, unsigned table,
    const std::array<std::uint32_t, 4>& colors) {
    std::vector<std::uint32_t> pixels(pattern_table_pixels * pattern_table_pixels);
    const std::uint16_t base = static_cast<std::uint16_t>(table * 0x1000);

    for (unsigned tile = 0; tile < 256; ++tile) {
        const unsigned tile_x = (tile % 16) * 8;
        const unsigned tile_y = (tile / 16) * 8;

        for (unsigned row = 0; row < 8; ++row) {
            const auto address = static_cast<std::uint16_t>(base + tile * 16 + row);
            const std::uint8_t low = peek_pattern(address);
            const std::uint8_t high = peek_pattern(static_cast<std::uint16_t>(address + 8));

            for (unsigned x = 0; x < 8; ++x) {
                const unsigned bit = 7 - x;
                const unsigned value = ((low >> bit) & 1U) | (((high >> bit) & 1U) << 1);

                pixels[(tile_y + row) * pattern_table_pixels + tile_x + x] = colors[value];
            }
        }
    }
    return pixels;
}

/*
 * The four nametables as one picture, 512 by 480 pixels: $2000 top left, $2400 top right, $2800
 * bottom left, $2C00 bottom right (each 32 by 30 tiles), as `peek_nametable` gives them, so tables
 * the board shares show the same tiles. A tile's byte names the pattern in the table `$2000` bit 4
 * selects, and the attribute byte at $23C0 + (row / 4) * 8 + column / 4 of its table gives the 2 bits
 * of its palette, per 2 by 2 tiles: bits 0-1 top left, 2-3 top right, 4-5 bottom left, 6-7 bottom
 * right (https://www.nesdev.org/wiki/PPU_attribute_tables). The palettes are the background's:
 * pixel 0 is the universal backdrop.
 */
constexpr unsigned nametables_pixels_wide = 512;
constexpr unsigned nametables_pixels_high = 480;

inline std::vector<std::uint32_t> nametables_image(
    const std::function<std::uint8_t(std::uint16_t)>& peek_nametable,
    const std::function<std::uint8_t(std::uint16_t)>& peek_pattern,
    const std::function<std::uint8_t(unsigned)>& peek_palette, unsigned pattern_table) {
    std::vector<std::uint32_t> pixels(nametables_pixels_wide * nametables_pixels_high);
    std::array<std::array<std::uint32_t, 4>, 4> palettes{};

    for (unsigned which = 0; which < 4; ++which) {
        palettes[which] = palette_colors(peek_palette, which);
    }
    for (unsigned ty = 0; ty < 60; ++ty) {
        for (unsigned tx = 0; tx < 64; ++tx) {
            const unsigned table = (tx / 32) + 2 * (ty / 30);
            const unsigned column = tx % 32;
            const unsigned row = ty % 30;
            const auto base = static_cast<std::uint16_t>(0x2000 + table * 0x400);
            const std::uint8_t tile = peek_nametable(static_cast<std::uint16_t>(base + row * 32 + column));
            const std::uint8_t attribute = peek_nametable(
                static_cast<std::uint16_t>(base + 0x3C0 + (row / 4) * 8 + column / 4));
            const unsigned shift = ((row % 4) / 2) * 4 + ((column % 4) / 2) * 2;
            const auto& colors = palettes[(attribute >> shift) & 3U];

            for (unsigned y = 0; y < 8; ++y) {
                const auto address = static_cast<std::uint16_t>(pattern_table * 0x1000 + tile * 16 + y);
                const std::uint8_t low = peek_pattern(address);
                const std::uint8_t high = peek_pattern(static_cast<std::uint16_t>(address + 8));

                for (unsigned x = 0; x < 8; ++x) {
                    const unsigned bit = 7 - x;
                    const unsigned value = ((low >> bit) & 1U) | (((high >> bit) & 1U) << 1);

                    pixels[(ty * 8 + y) * nametables_pixels_wide + tx * 8 + x] = colors[value];
                }
            }
        }
    }
    return pixels;
}

/* The top left of the 256 by 240 window the PPU shows, in the 512 by 480 picture, from the
 * temporary VRAM address t and the fine X (https://www.nesdev.org/wiki/PPU_scrolling): t is
 * `yyy NN YYYYY XXXXX`, the fine Y, the nametable (bit 10 the right half, 11 the lower), the coarse Y
 * and the coarse X. This is what the game last wrote with $2000 and $2005 (the PPU copies it to the
 * address it draws from at the start of a frame, and the X part at the start of a line), so a split
 * screen shows its last setting. The picture wraps: the window can run off its right or bottom edge
 * onto the left or top. */
struct ScrollPosition {
    unsigned x;
    unsigned y;
};

inline ScrollPosition scroll_position(std::uint16_t t, std::uint8_t fine_x) {
    const unsigned x = ((t >> 10) & 1U) * 256 + (t & 31U) * 8 + (fine_x & 7U);
    const unsigned y = ((t >> 11) & 1U) * 240 + ((t >> 5) & 31U) * 8 + ((t >> 12) & 7U);

    return {x % nametables_pixels_wide, y % nametables_pixels_high};
}

inline const char* mirroring_name(Mirroring mirroring) {
    switch (mirroring) {
    case Mirroring::horizontal:
        return "horizontal";
    case Mirroring::vertical:
        return "vertical";
    case Mirroring::four_screen:
        return "four-screen";
    case Mirroring::single_low:
        return "single-screen (low)";
    case Mirroring::single_high:
        return "single-screen (high)";
    }
    return "?";
}

/* What is at a pixel (x, y) of the nametable picture, as a line of text: the table, the tile's
 * column and row, the address of its byte and the byte, the attribute byte's address and the palette
 * it gives. Empty outside the picture. */
inline std::string nametable_tile_text(const std::function<std::uint8_t(std::uint16_t)>& peek_nametable,
                                       int x, int y) {
    if (x < 0 || y < 0 || x >= static_cast<int>(nametables_pixels_wide) ||
        y >= static_cast<int>(nametables_pixels_high)) {
        return {};
    }
    const unsigned tx = static_cast<unsigned>(x) / 8;
    const unsigned ty = static_cast<unsigned>(y) / 8;
    const unsigned table = (tx / 32) + 2 * (ty / 30);
    const unsigned column = tx % 32;
    const unsigned row = ty % 30;
    const unsigned base = 0x2000 + table * 0x400;
    const unsigned tile_address = base + row * 32 + column;
    const unsigned attribute_address = base + 0x3C0 + (row / 4) * 8 + column / 4;
    const std::uint8_t attribute = peek_nametable(static_cast<std::uint16_t>(attribute_address));
    const unsigned shift = ((row % 4) / 2) * 4 + ((column % 4) / 2) * 2;
    char text[128];

    std::snprintf(text, sizeof text, "$%04X  column %u row %u  tile $%02X  attribute $%04X = $%02X, palette %u",
                  tile_address, column, row, peek_nametable(static_cast<std::uint16_t>(tile_address)),
                  attribute_address, attribute, (attribute >> shift) & 3U);
    return text;
}

/*
 * Sprite memory (OAM) as 64 sprites of 4 bytes: Y, tile, attribute, X
 * (https://www.nesdev.org/wiki/PPU_OAM). Y is one less than the line the sprite's top row is drawn
 * on, so a Y of $EF or more puts it below the last line, where it never shows. The attribute's bits 0-1
 * are the palette (the sprites' four), bit 5 draws it behind the background, bits 6 and 7 flip it
 * across and down. With 8 by 8 sprites ($2000 bit 5 clear) the tile is in the pattern table bit 3
 * picks; with 8 by 16 the tile's bit 0 picks the table and the sprite is the even tile over the next.
 * (The flips and tile arithmetic are the PPU's own, `Ppu::fetch_sprite`.)
 */
struct SpriteInfo {
    std::uint8_t y;
    std::uint8_t tile;
    std::uint8_t attribute;
    std::uint8_t x;

    unsigned palette() const { return attribute & 3U; }
    bool behind() const { return (attribute & 0x20U) != 0; }
    bool flip_x() const { return (attribute & 0x40U) != 0; }
    bool flip_y() const { return (attribute & 0x80U) != 0; }
    bool hidden() const { return y >= 0xEF; }
};

inline SpriteInfo sprite_info(const std::function<std::uint8_t(unsigned)>& oam, unsigned index) {
    return {oam(index * 4), oam(index * 4 + 1), oam(index * 4 + 2), oam(index * 4 + 3)};
}

/* The 64 sprites as a sheet of 8 columns by 8 rows of cells, each 8 pixels wide and 8 or 16 tall
 * (`$2000` bit 5), drawn in their own sprite palette with their flips; a transparent pixel is dark
 * grey, and a sprite that is hidden (Y of $EF or more) is dimmed to a third. */
constexpr unsigned sprite_sheet_columns = 8;
constexpr unsigned sprite_sheet_rows = 8;
constexpr std::uint32_t sprite_transparent = 0x303030;

inline unsigned sprite_height(std::uint8_t ctrl) {
    return (ctrl & 0x20U) != 0 ? 16 : 8;
}

inline std::vector<std::uint32_t> sprite_sheet_image(
    const std::function<std::uint8_t(unsigned)>& oam,
    const std::function<std::uint8_t(std::uint16_t)>& peek_pattern,
    const std::function<std::uint8_t(unsigned)>& peek_palette, std::uint8_t ctrl) {
    const unsigned height = sprite_height(ctrl);
    const unsigned width = sprite_sheet_columns * 8;
    std::vector<std::uint32_t> pixels(width * sprite_sheet_rows * height);

    for (unsigned index = 0; index < 64; ++index) {
        const SpriteInfo sprite = sprite_info(oam, index);
        const auto colors = palette_colors(peek_palette, 4 + sprite.palette());
        const unsigned cell_x = (index % sprite_sheet_columns) * 8;
        const unsigned cell_y = (index / sprite_sheet_columns) * height;

        for (unsigned py = 0; py < height; ++py) {
            const unsigned row = sprite.flip_y() ? height - 1 - py : py;
            unsigned table = (ctrl & 0x08U) != 0 ? 1 : 0;
            unsigned tile = sprite.tile;

            if (height == 16) {
                table = sprite.tile & 1U;
                tile = (sprite.tile & 0xFEU) + (row >= 8 ? 1U : 0U);
            }
            const auto address = static_cast<std::uint16_t>(table * 0x1000 + tile * 16 + (row & 7U));
            const std::uint8_t low = peek_pattern(address);
            const std::uint8_t high = peek_pattern(static_cast<std::uint16_t>(address + 8));

            for (unsigned px = 0; px < 8; ++px) {
                const unsigned bit = sprite.flip_x() ? px : 7 - px;
                const unsigned value = ((low >> bit) & 1U) | (((high >> bit) & 1U) << 1);
                std::uint32_t color = value == 0 ? sprite_transparent : colors[value];

                if (sprite.hidden()) {
                    color = ((((color >> 16) & 0xFFU) / 3) << 16) | ((((color >> 8) & 0xFFU) / 3) << 8) |
                            ((color & 0xFFU) / 3);
                }
                pixels[(cell_y + py) * width + cell_x + px] = color;
            }
        }
    }
    return pixels;
}

/* A sprite as a line of text: its place, tile, palette and flags. */
inline std::string sprite_text(const std::function<std::uint8_t(unsigned)>& oam, unsigned index) {
    const SpriteInfo sprite = sprite_info(oam, index);
    char text[160];

    std::snprintf(text, sizeof text, "Sprite %u at $%02X: x %u, y %u%s, tile $%02X, palette %u%s%s%s",
                  index, index * 4, sprite.x, sprite.y, sprite.hidden() ? " (hidden)" : "", sprite.tile,
                  sprite.palette(), sprite.behind() ? ", behind the background" : "",
                  sprite.flip_x() ? ", flipped across" : "", sprite.flip_y() ? ", flipped down" : "");
    return text;
}

/* Where each part of a `format_hex_row` line is, in characters from its start, so that a pane can
 * draw a byte or a character on its own (to mark it): the two hex digits of byte i begin at
 * `byte[i]`, and the character of byte i is at `ascii + i`. */
struct HexRowLayout {
    std::vector<unsigned> byte;
    unsigned ascii = 0;
};

inline HexRowLayout hex_row_layout(unsigned width = 16) {
    HexRowLayout layout;
    unsigned column = 4;  // after the address

    for (unsigned i = 0; i < width; ++i) {
        column += i % (width / 2) == 0 ? 2 : 1;  // the gap before the byte, wider between halves
        layout.byte.push_back(column);
        column += 2;
    }
    layout.ascii = column + 3;  // two spaces and the opening bar
    return layout;
}

/*
 * One row of a hex dump, `width` bytes from `address` (taken as they come, wrapping at $FFFF), in
 * the usual form: the address, the bytes in two groups of half the width, and the bytes as
 * characters (`.` for the unprintable) between bars:
 * "C000  4C F5 C5 4C 12 34 56 78  9A BC DE F0 00 11 22 33  |LL.L.4VxZ.......|".
 */
inline std::string format_hex_row(const detail::PeekFunction& peek, std::uint16_t address,
                                  unsigned width = 16) {
    char text[16];
    std::string row;
    std::string characters;

    std::snprintf(text, sizeof text, "%04X", address);
    row = text;
    for (unsigned i = 0; i < width; ++i) {
        const std::uint8_t byte = peek(static_cast<std::uint16_t>(address + i));

        std::snprintf(text, sizeof text, "%s%02X", i % (width / 2) == 0 ? "  " : " ", byte);
        row += text;
        characters += byte >= 0x20 && byte < 0x7F ? static_cast<char>(byte) : '.';
    }
    return row + "  |" + characters + "|";
}

/*
 * The last `capacity` instructions the console ran, oldest first: the state before each one, in the
 * form of the nestest log ("8000  A9 12     LDA #$12     A:00 X:00 Y:00 P:24 SP:FD PPU:  0, 21
 * CYC:7"; CYC counts the cycles already run). `record` is for `Debugger::set_trace`, which calls it
 * at the end of every cycle; it keeps something only when the cycle ended an instruction, an
 * interrupt's entry or the reset sequence, where PC is the address of the next instruction. What it
 * keeps is small and made without formatting (the registers, the position, the instruction's bytes,
 * read with `peek`, which disturbs nothing); `line` turns one into text when it is asked for, from
 * those bytes, so a line shows what was about to run even if the memory has changed since.
 * Formatting at once made the window run at about three quarters of its speed.
 */
class TraceLog {
public:
    explicit TraceLog(std::size_t capacity) : records_(capacity) {}

    void record(Console& console, const CycleEvent& event) {
        const m6502_tick_result_t result = event.tick.result;

        if (records_.empty() || (result != M6502_TICK_INSTRUCTION_COMPLETE &&
                                 result != M6502_TICK_INTERRUPT_COMPLETE &&
                                 result != M6502_TICK_RESET_COMPLETE)) {
            return;
        }
        Record& r = records_[(first_ + count_) % records_.size()];
        const m6502_registers_t regs = console.cpu().registers();

        r.regs = regs;
        r.scanline = event.scanline;
        r.dot = event.dot;
        r.cycle = console.cpu_cycles();
        for (unsigned i = 0; i < 3; ++i) {
            r.bytes[i] = console.bus().peek(static_cast<std::uint16_t>(regs.pc + i));
        }
        if (count_ < records_.size()) {
            ++count_;
        } else {
            first_ = (first_ + 1) % records_.size();
        }
    }

    std::size_t size() const { return count_; }

    /* 0 is the oldest instruction kept. */
    std::string line(std::size_t index) const {
        const Record& r = records_[(first_ + index) % records_.size()];
        const auto next = detail::disassemble_via(
            [&r](std::uint16_t address) -> std::uint8_t {
                const auto offset = static_cast<std::uint16_t>(address - r.regs.pc);

                return offset < 3 ? r.bytes[offset] : 0;
            },
            r.regs.pc, 1);
        std::string bytes;

        if (!next.empty()) {
            for (unsigned i = 0; i < next[0].length && i < 3; ++i) {
                char byte[4];

                std::snprintf(byte, sizeof byte, i == 0 ? "%02X" : " %02X", r.bytes[i]);
                bytes += byte;
            }
        }
        char text[160];

        std::snprintf(text, sizeof text,
                      "%04X  %-9s %-12s A:%02X X:%02X Y:%02X P:%02X SP:%02X PPU:%3u,%3u CYC:%llu",
                      r.regs.pc, bytes.c_str(), next.empty() ? "?" : next[0].text.c_str(), r.regs.a,
                      r.regs.x, r.regs.y, r.regs.p, r.regs.sp, r.scanline, r.dot,
                      static_cast<unsigned long long>(r.cycle));
        return text;
    }

    /* Every line kept, oldest first, each ended by a newline: the form saved to a file. */
    std::string text() const {
        std::string all;

        for (std::size_t i = 0; i < count_; ++i) {
            all += line(i) + "\n";
        }
        return all;
    }

    void clear() {
        first_ = 0;
        count_ = 0;
    }

private:
    struct Record {
        m6502_registers_t regs{};
        std::uint8_t bytes[3] = {};
        unsigned scanline = 0;
        unsigned dot = 0;
        std::uint64_t cycle = 0;
    };

    std::vector<Record> records_;
    std::size_t first_ = 0;
    std::size_t count_ = 0;
};

}  // namespace qnes

#endif
