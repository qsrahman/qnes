/* The PPU's OAM, scroll, address and data ports, and the memory behind them. */
#include <ppu.h>

#include <cstdint>
#include <memory>

#include "test_common.h"
#include "test_ppu.h"

namespace {

using qnes::Ppu;

/* $2003 sets the address, $2004 stores at it and moves on, and reads leave it where it is. */
TEST(oam_data_stores_and_increments_the_address_on_a_write_only) {
    Ppu ppu;

    ppu.write_register(3, 0x05);
    CHECK(ppu.oam_addr() == 0x05);
    ppu.write_register(4, 0x11);
    ppu.write_register(4, 0x22);
    CHECK(ppu.oam_addr() == 0x07);
    ppu.write_register(3, 0x05);
    CHECK(ppu.read_register(4) == 0x11 && ppu.oam_addr() == 0x05);
    CHECK(ppu.read_register(4) == 0x11);
    ppu.write_register(3, 0x06);
    CHECK(ppu.read_register(4) == 0x22);
    CHECK(ppu.io_bus() == 0x22);  // the read loaded the latch
    ppu.write_register(3, 0xFF);
    ppu.write_register(4, 0x33);
    CHECK(ppu.oam_addr() == 0x00);  // the 8-bit address wraps
    ppu.write_register(3, 0xFF);
    CHECK(ppu.read_register(4) == 0x33);
    return true;
}

/* Bits 2-4 of a sprite's attribute byte (the third of each four) are not stored. */
TEST(oam_attribute_bits_2_to_4_read_as_zero) {
    Ppu ppu;

    for (unsigned i = 0; i < 8; ++i) {
        ppu.write_register(4, 0xFF);
    }
    for (unsigned i = 0; i < 8; ++i) {
        ppu.write_register(3, static_cast<std::uint8_t>(i));
        CHECK(ppu.read_register(4) == ((i & 3) == 2 ? 0xE3 : 0xFF));
    }
    return true;
}

TEST(a_control_write_sets_the_nametable_bits_of_t) {
    Ppu ppu;
    ppu.end_write_ignore();

    ppu.write_register(0, 0x03);
    CHECK(ppu.t() == 0x0C00 && ppu.v() == 0);
    ppu.write_register(0, 0x01);
    CHECK(ppu.t() == 0x0400);
    ppu.write_register(0, 0xFC);  // every other bit: nothing in t
    CHECK(ppu.t() == 0x0000);
    return true;
}

TEST(the_two_scroll_writes_fill_t_and_fine_x) {
    Ppu ppu;
    ppu.end_write_ignore();

    ppu.write_register(0, 0x02);  // t keeps the nametable bits it has
    ppu.write_register(5, 0xAB);  // 10101 011: coarse X 0x15, fine X 3
    CHECK(ppu.t() == 0x0815 && ppu.fine_x() == 3 && ppu.write_toggle() && ppu.v() == 0);
    ppu.write_register(5, 0x5E);  // 01011 110: coarse Y 0x0B, fine Y 6
    CHECK(ppu.t() == (0x6000 | 0x0800 | (0x0B << 5) | 0x15) && ppu.fine_x() == 3);
    CHECK(!ppu.write_toggle() && ppu.v() == 0);

    ppu.write_register(5, 0xFF);
    ppu.write_register(5, 0xFF);
    /* Every scroll bit is set, and nametable bit 10 (a $2000 bit) is not. */
    CHECK(ppu.t() == 0x7FFF - 0x0400 && ppu.fine_x() == 7);
    return true;
}

TEST(the_two_address_writes_fill_t_and_then_v) {
    Ppu ppu;
    ppu.end_write_ignore();

    ppu.write_register(5, 0x00);
    ppu.write_register(5, 0xFF);  // t bits 14-12 and 9-5 set
    CHECK(ppu.t() == 0x73E0);
    ppu.write_register(6, 0xFF);  // the first write: bits 5-0 to t 13-8, bit 14 cleared
    CHECK(ppu.t() == (0x3F00 | 0x00E0) && ppu.write_toggle());
    CHECK(ppu.v() == 0);          // v waits for the second
    ppu.write_register(6, 0x34);
    CHECK(ppu.t() == 0x3F34 && ppu.v() == 0x3F34 && !ppu.write_toggle());

    /* Bits 6 and 7 of the first byte are not used. */
    ppu.write_register(6, 0xC0);
    ppu.write_register(6, 0x00);
    CHECK(ppu.v() == 0x0000);
    return true;
}

TEST(a_status_read_makes_the_next_address_write_a_first_one) {
    Ppu ppu;
    ppu.end_write_ignore();

    ppu.write_register(6, 0x21);
    CHECK(ppu.write_toggle());
    (void)ppu.read_register(2);
    CHECK(!ppu.write_toggle());
    ppu.write_register(6, 0x3F);  // a first write again
    ppu.write_register(6, 0x10);
    CHECK(ppu.v() == 0x3F10);
    return true;
}

/* A fresh PPU on a board with CHR RAM, for the ports that reach the cartridge. */
struct Rig {
    std::unique_ptr<qnes::Nrom> nrom = board({});
    Ppu ppu{*nrom};

    Rig() { ppu.end_write_ignore(); }
};

/* Reads below the palettes are one behind: the first returns the buffer, then refills it. */
TEST(data_reads_are_one_behind_and_advance_the_address) {
    Rig rig;
    Ppu& ppu = rig.ppu;

    set_address(ppu, 0x0000);
    ppu.write_register(7, 0xAA);
    ppu.write_register(7, 0xBB);
    ppu.write_register(7, 0xCC);
    CHECK(ppu.v() == 0x0003);
    CHECK(rig.nrom->ppu_read(0x0000) == 0xAA && rig.nrom->ppu_read(0x0002) == 0xCC);

    set_address(ppu, 0x0000);
    CHECK(ppu.read_register(7) == 0x00);  // the buffer's old contents
    CHECK(ppu.read_register(7) == 0xAA);
    CHECK(ppu.read_register(7) == 0xBB);
    CHECK(ppu.v() == 0x0003);
    CHECK(ppu.io_bus() == 0xBB);
    return true;
}

TEST(a_write_does_not_touch_the_read_buffer) {
    Rig rig;
    Ppu& ppu = rig.ppu;

    set_address(ppu, 0x0010);
    ppu.write_register(7, 0x77);
    set_address(ppu, 0x0010);
    ppu.write_register(7, 0x88);  // a write between two sets of the address
    set_address(ppu, 0x0010);
    CHECK(ppu.read_register(7) == 0x00);  // still the initial buffer, not 0x77 or 0x88
    CHECK(ppu.read_register(7) == 0x88);  // what the first read fetched from $0010
    return true;
}

TEST(control_bit_2_makes_the_address_step_by_32) {
    Rig rig;
    Ppu& ppu = rig.ppu;

    ppu.write_register(0, 0x04);
    set_address(ppu, 0x0000);
    ppu.write_register(7, 0x01);
    CHECK(ppu.v() == 0x0020);
    ppu.write_register(7, 0x02);
    CHECK(ppu.v() == 0x0040);
    CHECK(rig.nrom->ppu_read(0x0000) == 0x01 && rig.nrom->ppu_read(0x0020) == 0x02);
    set_address(ppu, 0x0000);
    (void)ppu.read_register(7);
    CHECK(ppu.v() == 0x0020);
    ppu.write_register(0, 0x00);
    ppu.write_register(7, 0x03);
    CHECK(ppu.v() == 0x0021);
    return true;
}

/* v is 15 bits, and the address the port uses is its low 14. */
TEST(the_address_wraps_at_15_bits_and_the_port_uses_14) {
    Rig rig;
    Ppu& ppu = rig.ppu;

    set_address(ppu, 0x3FFF);
    ppu.write_register(7, 0x12);  // the last palette entry (a mirror of entry $1F)
    CHECK(ppu.v() == 0x4000);
    ppu.write_register(7, 0x34);  // bit 14 is not part of the address: this is $0000
    CHECK(rig.nrom->ppu_read(0x0000) == 0x34 && ppu.v() == 0x4001);

    Ppu high(*rig.nrom);
    high.end_write_ignore();
    high.write_register(6, 0x3F);
    high.write_register(6, 0xFF);
    for (unsigned i = 0; i < 0x4001; ++i) {
        high.write_register(7, 0x00);
    }
    CHECK(high.v() == 0x0000);  // 0x3FFF + 0x4001 = 0x8000, back to 0 in 15 bits
    return true;
}

TEST(nametable_memory_is_two_kilobytes_with_the_upper_range_mirrored) {
    Rig rig;
    Ppu& ppu = rig.ppu;

    set_address(ppu, 0x2123);
    ppu.write_register(7, 0x5C);
    set_address(ppu, 0x3123);  // $3000-$3EFF repeats $2000-$2EFF
    (void)ppu.read_register(7);
    CHECK(ppu.read_register(7) == 0x5C);
    return true;
}

TEST(the_palette_is_32_bytes_repeated_with_four_mirrored_backdrops) {
    Rig rig;
    Ppu& ppu = rig.ppu;

    auto write = [&ppu](std::uint16_t address, std::uint8_t value) {
        set_address(ppu, address);
        ppu.write_register(7, value);
    };
    auto read = [&ppu](std::uint16_t address) {
        set_address(ppu, address);
        return ppu.read_register(7) & 0x3F;
    };

    for (unsigned i = 0; i < 32; ++i) {
        write(static_cast<std::uint16_t>(0x3F00 + i), static_cast<std::uint8_t>(i));
    }
    /* The entries $10, $14, $18 and $1C are $00, $04, $08 and $0C: the last write wins. */
    CHECK(read(0x3F00) == 0x10 && read(0x3F04) == 0x14 && read(0x3F08) == 0x18 &&
          read(0x3F0C) == 0x1C);
    CHECK(read(0x3F10) == 0x10 && read(0x3F14) == 0x14 && read(0x3F18) == 0x18 &&
          read(0x3F1C) == 0x1C);
    /* The others are their own. */
    for (const unsigned entry : {1u, 2u, 3u, 5u, 6u, 7u, 9u, 0x0Du, 0x11u, 0x13u, 0x15u, 0x1Fu}) {
        CHECK(read(static_cast<std::uint16_t>(0x3F00 + entry)) == static_cast<int>(entry));
    }
    /* Writing through the background side is seen by the sprite side. */
    write(0x3F00, 0x2A);
    CHECK(read(0x3F10) == 0x2A);
    write(0x3F1C, 0x01);
    CHECK(read(0x3F0C) == 0x01);
    /* The 32 bytes repeat up to $3FFF. */
    write(0x3F01, 0x0F);
    CHECK(read(0x3F21) == 0x0F && read(0x3FE1) == 0x0F);
    write(0x3FFF, 0x05);
    CHECK(read(0x3F1F) == 0x05);
    /* Entries are 6 bits. */
    write(0x3F02, 0xFF);
    CHECK(read(0x3F02) == 0x3F);
    return true;
}

/* A palette read answers at once, with the latch in bits 7-6, and fills the buffer from beneath. */
TEST(a_palette_read_is_immediate_and_the_buffer_takes_the_nametable_beneath) {
    Rig rig;
    Ppu& ppu = rig.ppu;

    set_address(ppu, 0x2F05);
    ppu.write_register(7, 0x6E);  // the nametable byte under palette entry 5
    set_address(ppu, 0x3F05);
    ppu.write_register(7, 0x15);
    set_address(ppu, 0x3F05);
    ppu.write_register(3, 0xC0);  // puts 0xC0 on the latch
    CHECK(ppu.read_register(7) == (0xC0 | 0x15));
    CHECK(ppu.v() == 0x3F06);
    /* The buffer now has $6E: a read from the pattern tables returns it first. */
    set_address(ppu, 0x0000);
    CHECK(ppu.read_register(7) == 0x6E);

    /* An entry has 6 bits: a byte written with all eight comes back as 0x3F, and the latch (0)
     * fills the top two. */
    set_address(ppu, 0x3F02);
    ppu.write_register(7, 0xFF);
    set_address(ppu, 0x3F02);
    ppu.write_register(3, 0x00);
    CHECK(ppu.read_register(7) == 0x3F);
    return true;
}

TEST(greyscale_masks_palette_reads_and_not_writes) {
    Rig rig;
    Ppu& ppu = rig.ppu;

    set_address(ppu, 0x3F00);
    ppu.write_register(7, 0x2D);
    ppu.write_register(1, 0x01);  // greyscale
    set_address(ppu, 0x3F00);
    ppu.write_register(3, 0x00);
    CHECK(ppu.read_register(7) == 0x20);  // 0x2D & 0x30
    ppu.write_register(1, 0x00);
    set_address(ppu, 0x3F00);
    ppu.write_register(3, 0x00);
    CHECK(ppu.read_register(7) == 0x2D);  // the stored value is as written
    return true;
}

/* A PPU with no cartridge has no pattern tables: reads are 0 and writes are lost. */
TEST(without_a_cartridge_the_pattern_tables_are_empty) {
    Ppu ppu;

    set_address(ppu, 0x0010);
    ppu.write_register(7, 0x99);
    set_address(ppu, 0x0010);
    (void)ppu.read_register(7);
    CHECK(ppu.read_register(7) == 0x00);
    return true;
}

}  // namespace
