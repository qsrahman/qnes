/* The PPU's nametable mirroring, through each arrangement a board can wire. */
#include <ppu.h>

#include <cstdint>
#include <initializer_list>
#include <memory>
#include <optional>

#include "test_common.h"
#include "test_ppu.h"

namespace {

using qnes::Ppu;

/* A board with nothing but a settable mirroring, to try every arrangement. */
class MirrorBoard final : public qnes::Mapper {
public:
    qnes::Mirroring mode = qnes::Mirroring::horizontal;

    std::optional<std::uint8_t> cpu_read(std::uint16_t) override { return std::nullopt; }
    void cpu_write(std::uint16_t, std::uint8_t) override {}
    std::uint8_t ppu_read(std::uint16_t) override { return 0; }
    void ppu_write(std::uint16_t, std::uint8_t) override {}
    qnes::Mirroring mirroring() const override { return mode; }
    void state(qnes::StateIo&) override {}
};

using Offsets = std::initializer_list<std::uint16_t>;

constexpr std::uint16_t nametable_base[4] = {0x2000, 0x2400, 0x2800, 0x2C00};

/* A byte of nametable memory through $2006 and $2007: the second read returns what the first
 * fetched. */
std::uint8_t read_vram(Ppu& ppu, std::uint16_t address) {
    set_address(ppu, address);
    (void)ppu.read_register(7);
    return ppu.read_register(7);
}

void write_vram(Ppu& ppu, std::uint16_t address, std::uint8_t value) {
    set_address(ppu, address);
    ppu.write_register(7, value);
}

/*
 * Writes a different byte to the same offset of each nametable, in order, and reads them back: the
 * tables that share memory all show the last byte written to any of them. Offsets in the tile
 * bytes, the attribute bytes and the last byte are tried, as is the repeat at $3000.
 */
TEST(each_arrangement_shares_the_tables_it_should) {
    struct Case {
        qnes::Mirroring mode;
        std::uint8_t expected[4];  // what $2000, $2400, $2800 and $2C00 read back
    };
    const Case cases[] = {
        {qnes::Mirroring::horizontal, {0x11, 0x11, 0x13, 0x13}},
        {qnes::Mirroring::vertical, {0x12, 0x13, 0x12, 0x13}},
        {qnes::Mirroring::single_low, {0x13, 0x13, 0x13, 0x13}},
        {qnes::Mirroring::single_high, {0x13, 0x13, 0x13, 0x13}},
        {qnes::Mirroring::four_screen, {0x10, 0x11, 0x12, 0x13}},
    };

    for (const Case& c : cases) {
        for (const std::uint16_t offset : Offsets{0x000, 0x123, 0x3C0, 0x3C5, 0x3FF}) {
            MirrorBoard board;
            Ppu ppu(board);
            ppu.end_write_ignore();

            board.mode = c.mode;
            for (unsigned table = 0; table < 4; ++table) {
                write_vram(ppu, static_cast<std::uint16_t>(nametable_base[table] + offset),
                           static_cast<std::uint8_t>(0x10 + table));
            }
            for (unsigned table = 0; table < 4; ++table) {
                const auto address = static_cast<std::uint16_t>(nametable_base[table] + offset);

                CHECK(read_vram(ppu, address) == c.expected[table]);
                /* $3000-$3EFF repeats it (not the last 256 bytes, which are the palette). */
                if (address < 0x2F00) {
                    CHECK(read_vram(ppu, static_cast<std::uint16_t>(address + 0x1000)) ==
                          c.expected[table]);
                }
            }
        }
    }
    return true;
}

/* `poke_nametable` stores where the board's arrangement says and moves no register. */
TEST(poking_a_nametable_lands_where_the_arrangement_says_and_changes_nothing) {
    MirrorBoard board;
    Ppu ppu(board);

    board.mode = qnes::Mirroring::vertical;  // $2000 and $2800 are one table, $2400 and $2C00 the other
    set_address(ppu, 0x2155);
    const std::uint16_t v = ppu.v();

    ppu.poke_nametable(0x2155, 0x41);
    ppu.poke_nametable(0x2D55, 0x42);
    CHECK(ppu.peek_nametable(0x2955) == 0x41);  // the first table again
    CHECK(ppu.peek_nametable(0x2555) == 0x42);
    CHECK(ppu.v() == v);
    return true;
}

TEST(poking_sprite_memory_sets_the_byte_as_stored) {
    MirrorBoard board;
    Ppu ppu(board);

    ppu.poke_oam(0xFF, 0x7E);
    ppu.poke_oam(0x02, 0xFF);  // an attribute byte keeps bits 2-4 in what is stored
    CHECK(ppu.oam()[0xFF] == 0x7E);
    CHECK(ppu.oam()[0x02] == 0xFF);
    CHECK(ppu.oam_addr() == 0);
    return true;
}

/* `peek_nametable` gives what $2007 reads in every arrangement, and touches nothing: not the
 * address, not the read buffer. */
TEST(peeking_at_a_nametable_reads_as_the_port_does_and_changes_nothing) {
    const qnes::Mirroring modes[] = {qnes::Mirroring::horizontal, qnes::Mirroring::vertical,
                                     qnes::Mirroring::single_low, qnes::Mirroring::single_high,
                                     qnes::Mirroring::four_screen};

    for (const qnes::Mirroring mode : modes) {
        MirrorBoard board;
        Ppu ppu(board);

        board.mode = mode;
        for (unsigned table = 0; table < 4; ++table) {
            write_vram(ppu, static_cast<std::uint16_t>(nametable_base[table] + 0x155),
                       static_cast<std::uint8_t>(0x20 + table));
        }
        for (unsigned table = 0; table < 4; ++table) {
            const auto address = static_cast<std::uint16_t>(nametable_base[table] + 0x155);
            const std::uint8_t peeked = ppu.peek_nametable(address);

            CHECK(peeked == read_vram(ppu, address));
        }
        /* A peek between two reads leaves the second as it would have been: the buffer holds the
         * byte of the address v had, and v moves on from there. */
        set_address(ppu, 0x2155);
        (void)ppu.read_register(7);  // the buffer takes $2155, and v is $2156
        const std::uint16_t v = ppu.v();

        (void)ppu.peek_nametable(0x2000);
        CHECK(ppu.v() == v);
        CHECK(ppu.read_register(7) == ppu.peek_nametable(0x2155));  // the buffer, still $2155's
    }
    return true;
}

/* Every one of the 4096 bytes on a four-screen board is its own: none is lost to the offset. */
TEST(every_byte_of_four_tables_is_its_own) {
    MirrorBoard board;
    Ppu ppu(board);
    ppu.end_write_ignore();

    board.mode = qnes::Mirroring::four_screen;
    auto pattern = [](unsigned i) {
        return static_cast<std::uint8_t>(i * 37 + (i >> 8) * 11 + (i >> 10));
    };
    set_address(ppu, 0x2000);
    for (unsigned i = 0; i < 0x1000; ++i) {
        ppu.write_register(7, pattern(i));
    }
    set_address(ppu, 0x2000);
    (void)ppu.read_register(7);
    for (unsigned i = 0; i < 0x1000; ++i) {
        CHECK(ppu.read_register(7) == pattern(i));
    }
    return true;
}

/* The two single-screen boards are different tables, and four-screen uses four of its own. */
TEST(the_single_screen_boards_use_different_tables) {
    MirrorBoard board;
    Ppu ppu(board);
    ppu.end_write_ignore();

    board.mode = qnes::Mirroring::single_low;
    write_vram(ppu, 0x2000, 0xA1);
    board.mode = qnes::Mirroring::single_high;
    CHECK(read_vram(ppu, 0x2000) == 0x00);  // the other table is untouched
    write_vram(ppu, 0x2C00, 0xB2);
    CHECK(read_vram(ppu, 0x2400) == 0xB2);
    board.mode = qnes::Mirroring::single_low;
    CHECK(read_vram(ppu, 0x2800) == 0xA1);  // and the first is as it was
    return true;
}

/* A mapper that changes the arrangement keeps the memory: only the wiring moves. */
TEST(changing_the_arrangement_keeps_the_memory) {
    MirrorBoard board;
    Ppu ppu(board);
    ppu.end_write_ignore();

    board.mode = qnes::Mirroring::vertical;  // $2000=$2800 (the first table), $2400=$2C00
    write_vram(ppu, 0x2000, 0x41);
    write_vram(ppu, 0x2400, 0x42);
    board.mode = qnes::Mirroring::horizontal;  // $2000=$2400 (the first table), $2800=$2C00
    CHECK(read_vram(ppu, 0x2000) == 0x41 && read_vram(ppu, 0x2400) == 0x41);  // the first table
    CHECK(read_vram(ppu, 0x2800) == 0x42 && read_vram(ppu, 0x2C00) == 0x42);  // the second
    return true;
}

/* The iNES header's bit, through a real board: set means vertical, clear horizontal. */
TEST(a_cartridge_decides_through_its_mirroring) {
    for (const qnes::Mirroring mode : {qnes::Mirroring::vertical, qnes::Mirroring::horizontal}) {
        qnes::Cartridge cart;

        cart.prg.assign(16384, 0xEA);
        cart.chr_ram = true;
        cart.mirroring = mode;
        auto nrom = qnes::Nrom::create(std::move(cart));
        CHECK(nrom != nullptr);
        Ppu ppu(*nrom);
        ppu.end_write_ignore();

        write_vram(ppu, 0x2000, 0x77);
        const bool vertical = mode == qnes::Mirroring::vertical;
        CHECK((read_vram(ppu, 0x2800) == 0x77) == vertical);  // vertical: $2000 is $2800
        CHECK((read_vram(ppu, 0x2400) == 0x77) == !vertical);
    }
    return true;
}

/* A board that counts what the PPU's own bus tells it, and serves the pattern byte `address & $FF`. */
class CountingBoard final : public qnes::Mapper {
public:
    unsigned addresses_seen = 0;

    std::optional<std::uint8_t> cpu_read(std::uint16_t) override { return std::nullopt; }
    void cpu_write(std::uint16_t, std::uint8_t) override {}
    std::uint8_t ppu_read(std::uint16_t address) override {
        return static_cast<std::uint8_t>(address & 0xFF);
    }
    void ppu_write(std::uint16_t, std::uint8_t) override {}
    void ppu_address(std::uint16_t, std::uint64_t) override { ++addresses_seen; }
    qnes::Mirroring mirroring() const override { return qnes::Mirroring::horizontal; }
    void state(qnes::StateIo&) override {}
};

/* A debugger's read of the pattern tables is not an access of the PPU's bus, which would tell the
 * board the address (the MMC3's A12 filter, the MMC2's latches); the palette is the one the
 * PPU draws with, the sprite palettes' backdrops being the background's. */
TEST(peeking_the_pattern_tables_and_palette_touches_nothing) {
    CountingBoard board;
    Ppu ppu(board);
    ppu.end_write_ignore();

    CHECK(ppu.peek_pattern(0x0123) == 0x23);
    CHECK(ppu.peek_pattern(0x1FFF) == 0xFF);
    CHECK(ppu.peek_pattern(0x3123) == 0x23);  // $2000 and up wrap to the pattern space
    CHECK(board.addresses_seen == 0);
    write_vram(ppu, 0x3F00, 0x21);
    write_vram(ppu, 0x3F05, 0x16);
    write_vram(ppu, 0x3F11, 0x2A);
    CHECK(ppu.peek_palette(0) == 0x21 && ppu.peek_palette(5) == 0x16 && ppu.peek_palette(0x11) == 0x2A);
    CHECK(ppu.peek_palette(0x10) == 0x21);  // the sprite backdrop is the background's
    write_vram(ppu, 0x3F10, 0x0F);
    const unsigned seen = board.addresses_seen;

    CHECK(ppu.peek_palette(0) == 0x0F);
    (void)ppu.peek_pattern(0x0040);
    CHECK(board.addresses_seen == seen);  // the peeks told the board nothing
    return true;
}

}  // namespace
