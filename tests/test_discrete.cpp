/* UxROM, CNROM, AxROM, GxROM, the Sachen SA-008-A and the boards of mappers 11, 34, 71, 79, 140 and 180, driven through the Mapper interface and make_mapper. */
#include <discrete.h>

#include <cstdint>
#include <initializer_list>
#include <memory>

#include "test_common.h"

namespace {

using qnes::Cartridge;
using qnes::Mapper;
using qnes::Mirroring;

/* A PRG bank's bytes say which bank they are in: byte 0 is the bank number, the rest are not. */
Cartridge cartridge(std::uint8_t mapper, std::size_t prg_banks, std::size_t bank_size,
                    std::size_t chr_banks) {
    Cartridge cart;

    cart.mapper = mapper;
    cart.mirroring = Mirroring::vertical;
    for (std::size_t bank = 0; bank < prg_banks; ++bank) {
        for (std::size_t i = 0; i < bank_size; ++i) {
            cart.prg.push_back(static_cast<std::uint8_t>(i == 0 ? bank : 0x40 + bank));
        }
    }
    cart.chr_ram = chr_banks == 0;
    for (std::size_t bank = 0; bank < chr_banks; ++bank) {
        cart.chr.insert(cart.chr.end(), 8191, static_cast<std::uint8_t>(0x80 + bank));
        cart.chr.push_back(static_cast<std::uint8_t>(0xC0 + bank));  // the bank's last byte differs
    }
    return cart;
}

bool reads(Mapper& mapper, std::uint16_t address, std::uint8_t expected) {
    const auto value = mapper.cpu_read(address);

    return value.has_value() && *value == expected;
}

/* UxROM */

TEST(uxrom_starts_on_bank_0_and_fixes_the_last_at_c000) {
    auto board = qnes::make_mapper(cartridge(2, 8, 16384, 0));

    CHECK(board != nullptr);
    CHECK(reads(*board, 0x8000, 0));
    CHECK(reads(*board, 0xC000, 7));
    CHECK(reads(*board, 0xFFFF, 0x47));
    CHECK(reads(*board, 0xBFFF, 0x40));
    return true;
}

TEST(uxrom_register_switches_8000_bank_from_any_address_in_rom_space) {
    auto board = qnes::make_mapper(cartridge(2, 8, 16384, 0));

    CHECK(board != nullptr);
    board->cpu_write(0x8000, 3);
    CHECK(reads(*board, 0x8000, 3) && reads(*board, 0xBFFF, 0x43) && reads(*board, 0xC000, 7));
    board->cpu_write(0xFFFF, 5);
    CHECK(reads(*board, 0x8000, 5) && reads(*board, 0xC000, 7));
    board->cpu_write(0xA123, 6);
    CHECK(reads(*board, 0x8000, 6));
    return true;
}

/* UOROM has 16 banks, and four register bits. */
TEST(uxrom_with_16_banks_uses_four_bits) {
    auto board = qnes::make_mapper(cartridge(2, 16, 16384, 0));

    CHECK(board != nullptr);
    board->cpu_write(0x8000, 12);
    CHECK(reads(*board, 0x8000, 12) && reads(*board, 0xC000, 15));
    return true;
}

TEST(uxrom_bank_numbers_wrap_and_writes_below_8000_do_nothing) {
    auto board = qnes::make_mapper(cartridge(2, 8, 16384, 0));

    CHECK(board != nullptr);
    board->cpu_write(0x8000, 9);  // 9 % 8
    CHECK(reads(*board, 0x8000, 1));
    board->cpu_write(0x7FFF, 4);
    board->cpu_write(0x6000, 4);
    CHECK(reads(*board, 0x8000, 1));
    CHECK(!board->cpu_read(0x7FFF).has_value() && !board->cpu_read(0x6000).has_value());
    return true;
}

TEST(uxrom_chr_is_ram_and_the_header_decides_mirroring) {
    auto board = qnes::make_mapper(cartridge(2, 2, 16384, 0));

    CHECK(board != nullptr);
    board->ppu_write(0x1234, 0x5A);
    CHECK(board->ppu_read(0x1234) == 0x5A && board->ppu_read(0x0234) == 0);
    CHECK(board->mirroring() == Mirroring::vertical);
    return true;
}

TEST(uxrom_refuses_other_images) {
    CHECK(qnes::Uxrom::create(cartridge(0, 8, 16384, 0)) == nullptr);  // not mapper 2
    CHECK(qnes::Uxrom::create(cartridge(2, 1, 16384, 0)) == nullptr);  // one bank: no switching
    CHECK(qnes::Uxrom::create(cartridge(2, 2, 16384, 2)) == nullptr);  // 16 KB of CHR ROM
    CHECK(qnes::Uxrom::create(cartridge(2, 2, 16384, 1)) != nullptr);  // 8 KB of CHR ROM is fine
    return true;
}

/* CNROM */

TEST(cnrom_prg_is_unbanked_and_a_16k_rom_repeats) {
    auto big = qnes::make_mapper(cartridge(3, 2, 16384, 4));
    auto small = qnes::make_mapper(cartridge(3, 1, 16384, 4));

    CHECK(big != nullptr && small != nullptr);
    CHECK(reads(*big, 0x8000, 0) && reads(*big, 0xC000, 1));
    CHECK(reads(*small, 0x8000, 0) && reads(*small, 0xC000, 0));
    big->cpu_write(0x8000, 2);
    CHECK(reads(*big, 0x8000, 0) && reads(*big, 0xC000, 1));
    CHECK(!big->cpu_read(0x7FFF).has_value());
    return true;
}

TEST(cnrom_register_selects_the_8k_chr_bank) {
    auto board = qnes::make_mapper(cartridge(3, 2, 16384, 4));

    CHECK(board != nullptr);
    CHECK(board->ppu_read(0x0000) == 0x80 && board->ppu_read(0x1FFF) == 0xC0);
    board->cpu_write(0x8000, 2);
    CHECK(board->ppu_read(0x0000) == 0x82 && board->ppu_read(0x1FFF) == 0xC2);
    board->cpu_write(0xFFFF, 3);
    CHECK(board->ppu_read(0x1000) == 0x83);
    board->cpu_write(0x9000, 0x16);  // 0x16 % 4 == 2: the copy-protection bits fall away
    CHECK(board->ppu_read(0x0000) == 0x82);
    return true;
}

TEST(cnrom_chr_is_rom_and_the_header_decides_mirroring) {
    auto board = qnes::make_mapper(cartridge(3, 2, 16384, 2));

    CHECK(board != nullptr);
    board->ppu_write(0x0000, 0x11);
    CHECK(board->ppu_read(0x0000) == 0x80);
    CHECK(board->mirroring() == Mirroring::vertical);
    return true;
}

/* NES 2.0 submapper 2 of mappers 2, 3 and 7: the ROM drives the bus too, and the register gets the
 * AND of the written value and the ROM's byte at that address
 * (https://www.nesdev.org/wiki/Bus_conflict). Submapper 1 and iNES 1.0 images get the value as
 * written. The cartridge's bytes are 0x40 + the bank's number but for byte 0 of each bank. */
TEST(submapper_2_ands_a_register_write_with_the_rom_byte_there) {
    for (const std::uint8_t submapper : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{2}}) {
        const bool anded = submapper == 2;
        Cartridge uxrom = cartridge(2, 8, 16384, 0);
        Cartridge cnrom = cartridge(3, 2, 16384, 4);
        Cartridge axrom = cartridge(7, 4, 32768, 0);

        uxrom.submapper = cnrom.submapper = axrom.submapper = submapper;
        auto u = qnes::make_mapper(std::move(uxrom));
        auto c = qnes::make_mapper(std::move(cnrom));
        auto a = qnes::make_mapper(std::move(axrom));

        CHECK(u && c && a);
        /* UxROM: 2 written over the fixed last bank's 0x47 is 2 either way; then 7 over bank 2's
         * 0x42 is 2 with the conflict and 7 without. */
        u->cpu_write(0xC001, 2);
        CHECK(reads(*u, 0x8000, 2));
        u->cpu_write(0x8001, 7);
        CHECK(reads(*u, 0x8000, anded ? 2 : 7));
        /* CNROM: 3 over the ROM's 0x41 at $C001 is 1, against 3. */
        c->cpu_write(0xC001, 3);
        CHECK(c->ppu_read(0x1FFF) == (anded ? 0xC1 : 0xC3));
        /* AxROM: 0x13 over the ROM's 0x40 is 0, so bank 0 and the first nametable, against bank 3
         * and the second. */
        a->cpu_write(0x8001, 0x13);
        CHECK(reads(*a, 0x8000, anded ? 0 : 3));
        CHECK(a->mirroring() == (anded ? Mirroring::single_low : Mirroring::single_high));
    }
    return true;
}

TEST(cnrom_refuses_other_images) {
    CHECK(qnes::Cnrom::create(cartridge(0, 2, 16384, 4)) == nullptr);
    CHECK(qnes::Cnrom::create(cartridge(3, 4, 16384, 4)) == nullptr);  // 64 KB of PRG
    CHECK(qnes::Cnrom::create(cartridge(3, 2, 16384, 0)) == nullptr);  // CHR RAM
    Cartridge small_chr = cartridge(3, 2, 16384, 1);
    small_chr.chr.resize(2048);  // under one bank: a bank number would index past it
    CHECK(qnes::Cnrom::create(small_chr) == nullptr);
    return true;
}

/* AxROM */

TEST(axrom_register_selects_a_32k_bank_and_ignores_the_other_bits) {
    auto board = qnes::make_mapper(cartridge(7, 4, 32768, 0));

    CHECK(board != nullptr);
    CHECK(reads(*board, 0x8000, 0) && reads(*board, 0xFFFF, 0x40));
    board->cpu_write(0x8000, 2);
    CHECK(reads(*board, 0x8000, 2) && reads(*board, 0xFFFF, 0x42));
    board->cpu_write(0xC000, 0xE9);  // bits 7-5 and 3 are not used: bank 1
    CHECK(reads(*board, 0x8000, 1));
    board->cpu_write(0x8000, 6);  // 6 % 4
    CHECK(reads(*board, 0x8000, 2));
    CHECK(!board->cpu_read(0x7FFF).has_value());
    return true;
}

TEST(axrom_uses_three_bits_for_up_to_8_banks_and_not_bit_3) {
    auto board = qnes::make_mapper(cartridge(7, 8, 32768, 0));

    CHECK(board != nullptr);
    board->cpu_write(0x8000, 5);
    CHECK(reads(*board, 0x8000, 5));
    board->cpu_write(0x8000, 0x0A);  // bit 3 set, bits 2-0 = 2
    CHECK(reads(*board, 0x8000, 2));

    /* Past 256 KB some emulators use bit 3 too (the wiki); here the board is the standard one. */
    auto oversize = qnes::make_mapper(cartridge(7, 16, 32768, 0));

    CHECK(oversize != nullptr);
    oversize->cpu_write(0x8000, 0x0A);
    CHECK(reads(*oversize, 0x8000, 2));
    return true;
}

TEST(axrom_bit_4_picks_the_single_screen_table) {
    auto board = qnes::make_mapper(cartridge(7, 4, 32768, 0));

    CHECK(board != nullptr);
    CHECK(board->mirroring() == Mirroring::single_low);
    board->cpu_write(0x8000, 0x10);
    CHECK(board->mirroring() == Mirroring::single_high);
    board->cpu_write(0x8000, 0x03);
    CHECK(board->mirroring() == Mirroring::single_low);
    board->cpu_write(0x8000, 0x13);
    CHECK(board->mirroring() == Mirroring::single_high && reads(*board, 0x8000, 3));
    return true;
}

TEST(axrom_chr_is_ram) {
    auto board = qnes::make_mapper(cartridge(7, 2, 32768, 0));

    CHECK(board != nullptr);
    board->ppu_write(0x0FFF, 0x77);
    CHECK(board->ppu_read(0x0FFF) == 0x77);
    return true;
}

TEST(axrom_refuses_other_images) {
    CHECK(qnes::Axrom::create(cartridge(0, 2, 32768, 0)) == nullptr);
    CHECK(qnes::Axrom::create(cartridge(7, 1, 16384, 0)) == nullptr);  // not a multiple of 32 KB
    CHECK(qnes::Axrom::create(cartridge(7, 2, 32768, 2)) == nullptr);
    return true;
}

TEST(make_mapper_picks_the_board_by_number_and_refuses_the_rest) {
    CHECK(qnes::make_mapper(cartridge(0, 2, 16384, 1)) != nullptr);
    CHECK(qnes::make_mapper(cartridge(1, 2, 16384, 1)) != nullptr);
    CHECK(qnes::make_mapper(cartridge(5, 2, 16384, 1)) == nullptr);
    CHECK(qnes::make_mapper(cartridge(9, 2, 16384, 1)) == nullptr);
    CHECK(qnes::make_mapper(cartridge(66, 1, 16384, 1)) == nullptr);  // 16 KB of PRG
    CHECK(qnes::make_mapper(cartridge(66, 1, 32768, 1)) != nullptr);
    return true;
}

/* GxROM */

TEST(gxrom_starts_on_banks_0_and_the_register_names_both) {
    auto board = qnes::make_mapper(cartridge(66, 4, 32768, 4));

    CHECK(board != nullptr);
    CHECK(reads(*board, 0x8000, 0) && reads(*board, 0xFFFF, 0x40));
    CHECK(board->ppu_read(0x0000) == 0x80 && board->ppu_read(0x1FFF) == 0xC0);
    board->cpu_write(0x8000, 0x21);  // PRG bank 2, CHR bank 1
    CHECK(reads(*board, 0x8000, 2) && reads(*board, 0x8001, 0x42) && reads(*board, 0xFFFF, 0x42));
    CHECK(board->ppu_read(0x0000) == 0x81 && board->ppu_read(0x1FFF) == 0xC1);
    board->cpu_write(0xBEEF, 0x13);  // anywhere in $8000 to $FFFF: PRG 1, CHR 3
    CHECK(reads(*board, 0x8000, 1));
    CHECK(board->ppu_read(0x0000) == 0x83);
    return true;
}

TEST(gxrom_ignores_the_unused_bits_and_writes_below_8000) {
    auto board = qnes::make_mapper(cartridge(66, 4, 32768, 4));

    CHECK(board != nullptr);
    board->cpu_write(0x8000, 0xCC | 0x21);  // bits 2, 3, 6 and 7 set as well
    CHECK(reads(*board, 0x8000, 2) && board->ppu_read(0x0000) == 0x81);
    board->cpu_write(0x7FFF, 0x33);
    board->cpu_write(0x6000, 0x33);
    CHECK(reads(*board, 0x8000, 2) && board->ppu_read(0x0000) == 0x81);
    CHECK(!board->cpu_read(0x6000).has_value());  // no PRG RAM: open bus
    return true;
}

/* An MHROM has 64 KB of PRG and 16 KB of CHR: two banks of each, so bit 5 and bit 1 are lost. */
TEST(gxrom_bank_numbers_wrap_on_the_smaller_mhrom) {
    auto board = qnes::make_mapper(cartridge(66, 2, 32768, 2));

    CHECK(board != nullptr);
    board->cpu_write(0x8000, 0x33);  // PRG 3 -> 1, CHR 3 -> 1
    CHECK(reads(*board, 0x8000, 1));
    CHECK(board->ppu_read(0x0000) == 0x81);
    board->cpu_write(0x8000, 0x22);  // PRG 2 -> 0, CHR 2 -> 0
    CHECK(reads(*board, 0x8000, 0));
    CHECK(board->ppu_read(0x0000) == 0x80);
    return true;
}

TEST(gxrom_chr_is_rom_and_the_header_decides_mirroring) {
    Cartridge cart = cartridge(66, 4, 32768, 4);

    cart.mirroring = Mirroring::horizontal;
    auto board = qnes::make_mapper(cart);

    CHECK(board != nullptr);
    CHECK(board->mirroring() == Mirroring::horizontal);
    board->cpu_write(0x8000, 0x21);
    CHECK(board->mirroring() == Mirroring::horizontal);  // no register touches it
    board->ppu_write(0x0000, 0x55);
    CHECK(board->ppu_read(0x0000) == 0x81);  // a write to ROM does nothing
    return true;
}

TEST(gxrom_refuses_other_images) {
    CHECK(qnes::Gxrom::create(cartridge(0, 4, 32768, 4)) == nullptr);   // not mapper 66
    CHECK(qnes::Gxrom::create(cartridge(66, 1, 16384, 4)) == nullptr);  // not a multiple of 32 KB
    CHECK(qnes::Gxrom::create(cartridge(66, 4, 32768, 0)) == nullptr);  // CHR RAM
    CHECK(qnes::Gxrom::create(cartridge(66, 4, 32768, 1)) != nullptr);  // 8 KB of CHR is fine
    return true;
}

/* Mapper 148 */

/* A PRG whose bytes are 0xFF past the first of each bank, so a write at $8001 meets no conflict. */
Cartridge sachen(std::size_t prg_banks, std::size_t chr_banks) {
    Cartridge cart = cartridge(148, prg_banks, 32768, chr_banks);

    for (std::size_t i = 0; i < cart.prg.size(); ++i) {
        if (i % 32768 != 0) {
            cart.prg[i] = 0xFF;
        }
    }
    return cart;
}

TEST(sa008a_register_names_a_32k_prg_bank_with_bit_3_and_an_8k_chr_bank_with_bits_0_to_2) {
    auto board = qnes::make_mapper(sachen(2, 8));

    CHECK(board != nullptr);
    CHECK(reads(*board, 0x8000, 0) && board->ppu_read(0x0000) == 0x80);
    board->cpu_write(0x8001, 0x0B);  // PRG bank 1, CHR bank 3
    CHECK(reads(*board, 0x8000, 1) && reads(*board, 0xFFFF, 0xFF));
    CHECK(board->ppu_read(0x0000) == 0x83 && board->ppu_read(0x1FFF) == 0xC3);
    board->cpu_write(0xFFFF, 0x07);  // anywhere in $8000 to $FFFF: PRG 0, CHR 7
    CHECK(reads(*board, 0x8000, 0));
    CHECK(board->ppu_read(0x0000) == 0x87);
    return true;
}

TEST(sa008a_ignores_the_high_bits_and_writes_below_8000) {
    auto board = qnes::make_mapper(sachen(2, 8));

    CHECK(board != nullptr);
    board->cpu_write(0x8001, 0xF0 | 0x0A);  // bits 4 to 7 set as well: PRG 1, CHR 2
    CHECK(reads(*board, 0x8000, 1) && board->ppu_read(0x0000) == 0x82);
    board->cpu_write(0x4100, 0x05);  // where mapper 79 has its register: nothing here
    board->cpu_write(0x7FFF, 0x05);
    CHECK(reads(*board, 0x8000, 1) && board->ppu_read(0x0000) == 0x82);
    CHECK(!board->cpu_read(0x6000).has_value());  // no PRG RAM: open bus
    return true;
}

/* A write is ANDed with the ROM byte it meets: $8000 holds the bank number, here 1, and $8001 $FF. */
TEST(sa008a_writes_have_bus_conflicts_with_the_rom) {
    auto board = qnes::make_mapper(sachen(2, 8));

    CHECK(board != nullptr);
    board->cpu_write(0x8001, 0x0F);  // $FF in the ROM: PRG 1, CHR 7
    CHECK(reads(*board, 0x8000, 1) && board->ppu_read(0x0000) == 0x87);
    board->cpu_write(0x8000, 0x0E);  // the ROM byte is 1 (the bank): 0x0E & 1 = 0, PRG 0, CHR 0
    CHECK(reads(*board, 0x8000, 0) && board->ppu_read(0x0000) == 0x80);
    return true;
}

TEST(sa008a_bank_numbers_wrap_on_smaller_images) {
    auto board = qnes::make_mapper(sachen(1, 2));  // 32 KB of PRG, 16 KB of CHR

    CHECK(board != nullptr);
    board->cpu_write(0x8001, 0x0F);  // PRG 1 -> 0, CHR 7 -> 1
    CHECK(reads(*board, 0x8000, 0));
    CHECK(board->ppu_read(0x0000) == 0x81);
    return true;
}

TEST(sa008a_chr_is_rom_and_the_header_decides_mirroring) {
    Cartridge cart = sachen(2, 8);

    cart.mirroring = Mirroring::horizontal;
    auto board = qnes::make_mapper(cart);

    CHECK(board != nullptr);
    board->cpu_write(0x8001, 0x0B);
    CHECK(board->mirroring() == Mirroring::horizontal);
    board->ppu_write(0x0000, 0x55);
    CHECK(board->ppu_read(0x0000) == 0x83);  // a write to ROM does nothing
    return true;
}

TEST(sa008a_refuses_other_images) {
    CHECK(qnes::Sa008a::create(cartridge(66, 2, 32768, 4)) == nullptr);   // not mapper 148
    CHECK(qnes::Sa008a::create(cartridge(148, 1, 16384, 4)) == nullptr);  // not a multiple of 32 KB
    CHECK(qnes::Sa008a::create(cartridge(148, 2, 32768, 0)) == nullptr);  // CHR RAM
    CHECK(qnes::Sa008a::create(cartridge(148, 2, 32768, 1)) != nullptr);
    return true;
}

/* Mappers 11, 34, 71, 79, 140 and 180. The ROM bytes after a bank's first are $40 + the bank, so a
 * write meets a ROM byte it can be ANDed with (bit 6 only). */
Cartridge filled(std::uint8_t mapper, std::size_t prg_banks, std::size_t bank_size,
                 std::size_t chr_banks) {
    Cartridge cart = cartridge(mapper, prg_banks, bank_size, chr_banks);

    for (std::size_t i = 0; i < cart.prg.size(); ++i) {
        if (i % bank_size != 0) {
            cart.prg[i] = 0xFF;
        }
    }
    return cart;
}

TEST(color_dreams_register_is_cccc_llpp_and_the_lockout_bits_do_nothing) {
    auto board = qnes::make_mapper(cartridge(11, 4, 32768, 16));

    CHECK(board != nullptr);
    CHECK(reads(*board, 0x8000, 0) && board->ppu_read(0x0000) == 0x80);
    board->cpu_write(0x8000, 0x37);  // CHR 3, lockout 01, PRG 3
    CHECK(reads(*board, 0x8000, 3) && board->ppu_read(0x0000) == 0x83);
    board->cpu_write(0xFFFF, 0xF1);  // CHR 15, lockout 00, PRG 1
    CHECK(reads(*board, 0x8000, 1) && board->ppu_read(0x1FFF) == 0xCF);
    board->cpu_write(0x7FFF, 0x00);  // below $8000: nothing
    CHECK(reads(*board, 0x8000, 1));
    CHECK(!board->cpu_read(0x6000).has_value());
    return true;
}

TEST(color_dreams_has_bus_conflicts_only_on_submapper_2) {
    Cartridge cart = cartridge(11, 4, 32768, 16);

    cart.prg[1] = 0x03;  // the ROM byte at $8001
    auto none = qnes::make_mapper(cart);

    CHECK(none != nullptr);
    none->cpu_write(0x8001, 0x13);
    CHECK(reads(*none, 0x8000, 3) && none->ppu_read(0x0000) == 0x81);  // PRG 3, CHR 1
    cart.submapper = 2;
    auto conflict = qnes::make_mapper(cart);

    CHECK(conflict != nullptr);
    conflict->cpu_write(0x8001, 0x13);  // 0x13 & 0x03: PRG 3, CHR 0
    CHECK(reads(*conflict, 0x8000, 3) && conflict->ppu_read(0x0000) == 0x80);
    return true;
}

TEST(color_dreams_refuses_other_images) {
    CHECK(qnes::ColorDreams::create(cartridge(66, 2, 32768, 4)) == nullptr);
    CHECK(qnes::ColorDreams::create(cartridge(11, 1, 16384, 4)) == nullptr);  // not 32 KB
    CHECK(qnes::ColorDreams::create(cartridge(11, 2, 32768, 0)) == nullptr);  // CHR RAM
    return true;
}

TEST(bnrom_register_names_a_32k_prg_bank_and_chr_is_ram) {
    auto board = qnes::make_mapper(cartridge(34, 4, 32768, 0));

    CHECK(board != nullptr);
    board->cpu_write(0x8000, 2);
    CHECK(reads(*board, 0x8000, 2));
    board->cpu_write(0xFFFF, 0xFE);  // only bits 0 and 1: bank 2
    CHECK(reads(*board, 0x8000, 2));
    board->ppu_write(0x0010, 0x77);
    CHECK(board->ppu_read(0x0010) == 0x77);
    return true;
}

TEST(bnrom_refuses_nina_001_and_other_images) {
    Cartridge cart = cartridge(34, 2, 32768, 0);

    cart.submapper = 1;  // NINA-001: its registers are at $7FFD to $7FFF, over PRG RAM
    CHECK(qnes::Bnrom::create(cart) == nullptr);
    CHECK(qnes::Bnrom::create(cartridge(34, 2, 32768, 2)) == nullptr);  // CHR ROM over 8 KB
    CHECK(qnes::Bnrom::create(cartridge(34, 2, 32768, 1)) != nullptr);
    CHECK(qnes::Bnrom::create(cartridge(7, 2, 32768, 0)) == nullptr);
    return true;
}

TEST(bnrom_has_bus_conflicts_on_submapper_2) {
    Cartridge cart = filled(34, 4, 32768, 0);

    cart.submapper = 2;
    auto board = qnes::make_mapper(cart);

    CHECK(board != nullptr);
    board->cpu_write(0x8001, 0x03);  // $FF in the ROM: bank 3
    CHECK(reads(*board, 0x8000, 3));
    board->cpu_write(0x8000, 0x01);  // the ROM byte is the bank number, 3: 1 & 3 = 1
    CHECK(reads(*board, 0x8000, 1));
    return true;
}

TEST(camerica_switches_8000_and_fixes_the_last_bank_at_c000) {
    auto board = qnes::make_mapper(cartridge(71, 8, 16384, 0));

    CHECK(board != nullptr);
    CHECK(reads(*board, 0x8000, 0) && reads(*board, 0xC000, 7));
    board->cpu_write(0xC000, 3);
    CHECK(reads(*board, 0x8000, 3) && reads(*board, 0xC000, 7));
    board->cpu_write(0xFFFF, 0x1B);  // four bits: 11 wraps on 8 banks to 3
    CHECK(reads(*board, 0x8000, 3));
    board->cpu_write(0x9000, 0x10);  // not Fire Hawk: no register here
    CHECK(reads(*board, 0x8000, 3) && board->mirroring() == Mirroring::vertical);
    board->cpu_write(0xBFFF, 0x05);
    CHECK(reads(*board, 0x8000, 3));
    return true;
}

TEST(camerica_submapper_1_has_the_single_screen_register_at_8000_to_9fff) {
    Cartridge cart = cartridge(71, 8, 16384, 0);

    cart.submapper = 1;
    auto board = qnes::make_mapper(cart);

    CHECK(board != nullptr);
    CHECK(board->mirroring() == Mirroring::vertical);  // the header's until written
    board->cpu_write(0x9000, 0x10);
    CHECK(board->mirroring() == Mirroring::single_high);
    board->cpu_write(0x8000, 0x00);
    CHECK(board->mirroring() == Mirroring::single_low);
    board->cpu_write(0xA000, 0x10);  // $A000 to $BFFF is no register
    CHECK(board->mirroring() == Mirroring::single_low);
    CHECK(reads(*board, 0x8000, 0));
    return true;
}

TEST(camerica_refuses_other_images) {
    CHECK(qnes::Camerica::create(cartridge(2, 8, 16384, 0)) == nullptr);
    CHECK(qnes::Camerica::create(cartridge(71, 1, 16384, 0)) == nullptr);  // 16 KB: no last bank
    CHECK(qnes::Camerica::create(cartridge(71, 8, 16384, 2)) == nullptr);  // CHR ROM over 8 KB
    return true;
}

TEST(nina_006_register_is_at_4100_to_5fff_with_the_wikis_address_mask) {
    auto board = qnes::make_mapper(cartridge(79, 2, 32768, 8));

    CHECK(board != nullptr);
    board->cpu_write(0x4100, 0x0B);  // PRG 1, CHR 3
    CHECK(reads(*board, 0x8000, 1) && board->ppu_read(0x0000) == 0x83);
    board->cpu_write(0x5FFF, 0x02);  // A8 set: in
    CHECK(reads(*board, 0x8000, 0) && board->ppu_read(0x0000) == 0x82);
    board->cpu_write(0x4101, 0xFF);  // the high bits are unused: PRG 1, CHR 7
    CHECK(reads(*board, 0x8000, 1) && board->ppu_read(0x0000) == 0x87);
    for (const std::uint16_t address :
         std::initializer_list<std::uint16_t>{0x4000, 0x4200, 0x4020, 0x6100, 0x8000, 0xFFFF, 0x7100}) {
        board->cpu_write(address, 0x00);  // A8 clear, A13 set or A15 set: not the register
        CHECK(reads(*board, 0x8000, 1) && board->ppu_read(0x0000) == 0x87);
    }
    CHECK(!board->cpu_read(0x6000).has_value());  // no PRG RAM
    return true;
}

TEST(nina_006_refuses_other_images) {
    CHECK(qnes::Nina006::create(cartridge(79, 2, 32768, 0)) == nullptr);  // CHR RAM
    CHECK(qnes::Nina006::create(cartridge(79, 1, 16384, 2)) == nullptr);  // PRG not 32 KB
    CHECK(qnes::Nina006::create(cartridge(148, 2, 32768, 2)) == nullptr);
    return true;
}

TEST(jf11_register_is_at_6000_to_7fff_and_names_32k_of_prg_and_8k_of_chr) {
    auto board = qnes::make_mapper(cartridge(140, 4, 32768, 16));

    CHECK(board != nullptr);
    board->cpu_write(0x6000, 0x23);  // PRG 2, CHR 3
    CHECK(reads(*board, 0x8000, 2) && board->ppu_read(0x0000) == 0x83);
    board->cpu_write(0x7FFF, 0x3F);  // PRG 3, CHR 15
    CHECK(reads(*board, 0x8000, 3) && board->ppu_read(0x1FFF) == 0xCF);
    board->cpu_write(0x8000, 0x00);  // the ROM is no register
    board->cpu_write(0x5FFF, 0x00);
    CHECK(reads(*board, 0x8000, 3) && board->ppu_read(0x0000) == 0x8F);
    CHECK(!board->cpu_read(0x6000).has_value());  // the register takes the RAM's place
    return true;
}

TEST(jf11_refuses_other_images) {
    CHECK(qnes::Jf11::create(cartridge(140, 2, 32768, 0)) == nullptr);
    CHECK(qnes::Jf11::create(cartridge(140, 1, 16384, 2)) == nullptr);
    CHECK(qnes::Jf11::create(cartridge(66, 2, 32768, 2)) == nullptr);
    return true;
}

TEST(mapper_180_fixes_the_first_bank_at_8000_and_switches_c000) {
    auto board = qnes::make_mapper(filled(180, 8, 16384, 0));

    CHECK(board != nullptr);
    CHECK(reads(*board, 0x8000, 0) && reads(*board, 0xC000, 0));
    board->cpu_write(0x8001, 0x03);  // $FF in the ROM
    CHECK(reads(*board, 0x8000, 0) && reads(*board, 0xC000, 3) && reads(*board, 0xFFFF, 0xFF));
    board->cpu_write(0xC001, 0x0F);  // three bits: 7
    CHECK(reads(*board, 0xC000, 7) && reads(*board, 0x8000, 0));
    return true;
}

/* The page lists the conflicts as the board's: the ROM byte at $8000 is the bank number, 0. */
TEST(mapper_180_writes_have_bus_conflicts_with_the_rom) {
    auto board = qnes::make_mapper(filled(180, 8, 16384, 0));

    CHECK(board != nullptr);
    board->cpu_write(0x8001, 0x05);
    CHECK(reads(*board, 0xC000, 5));
    board->cpu_write(0x8000, 0x06);  // 6 & 0 = 0
    CHECK(reads(*board, 0xC000, 0));
    return true;
}

TEST(mapper_180_refuses_other_images) {
    CHECK(qnes::Uxrom180::create(cartridge(2, 8, 16384, 0)) == nullptr);
    CHECK(qnes::Uxrom180::create(cartridge(180, 1, 16384, 0)) == nullptr);
    CHECK(qnes::Uxrom180::create(cartridge(180, 8, 16384, 2)) == nullptr);
    return true;
}

}  // namespace
