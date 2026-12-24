/* UxROM, CNROM and AxROM, driven through the Mapper interface and make_mapper. */
#include <discrete.h>

#include <cstdint>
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

TEST(cnrom_refuses_other_images) {
    CHECK(qnes::Cnrom::create(cartridge(0, 2, 16384, 4)) == nullptr);
    CHECK(qnes::Cnrom::create(cartridge(3, 4, 16384, 4)) == nullptr);  // 64 KB of PRG
    CHECK(qnes::Cnrom::create(cartridge(3, 2, 16384, 0)) == nullptr);  // CHR RAM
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
    CHECK(qnes::make_mapper(cartridge(66, 2, 16384, 1)) == nullptr);
    return true;
}

}  // namespace
