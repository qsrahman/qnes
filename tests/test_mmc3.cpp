/* MMC3, driven through the Mapper interface, and its IRQ counter against the PPU. */
#include <console.h>
#include <mmc3.h>

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <memory>
#include <vector>

#include "test_common.h"

namespace {

using qnes::Cartridge;
using qnes::Mapper;
using qnes::Mirroring;

/* 8 KB PRG banks whose bytes are the bank's number (byte 0) and 0x40 + number; CHR in 1 KB banks
 * of 0x80 + number, whose last byte is 0xC0 + number. */
Cartridge cartridge(std::size_t prg_banks, std::size_t chr_banks) {
    Cartridge cart;

    cart.mapper = 4;
    cart.mirroring = Mirroring::vertical;
    for (std::size_t bank = 0; bank < prg_banks; ++bank) {
        for (std::size_t i = 0; i < 8192; ++i) {
            cart.prg.push_back(static_cast<std::uint8_t>(i == 0 ? bank : 0x40 + bank));
        }
    }
    cart.chr_ram = chr_banks == 0;
    for (std::size_t bank = 0; bank < chr_banks; ++bank) {
        cart.chr.insert(cart.chr.end(), 1023, static_cast<std::uint8_t>(0x80 + bank));
        cart.chr.push_back(static_cast<std::uint8_t>(0xC0 + bank));
    }
    return cart;
}

std::unique_ptr<qnes::Mmc3> board(std::size_t prg_banks = 32, std::size_t chr_banks = 64) {
    return qnes::Mmc3::create(cartridge(prg_banks, chr_banks));
}

bool reads(Mapper& mapper, std::uint16_t address, std::uint8_t expected) {
    const auto value = mapper.cpu_read(address);

    return value.has_value() && *value == expected;
}

/* Loads bank register r: $8000 with r and the mode bits, then $8001 with the number. */
void set_bank(Mapper& m, unsigned r, std::uint8_t number, std::uint8_t mode_bits = 0) {
    m.cpu_write(0x8000, static_cast<std::uint8_t>(r | mode_bits));
    m.cpu_write(0x8001, number);
}

constexpr std::uint8_t prg_mode_1 = 0x40;
constexpr std::uint8_t chr_inversion = 0x80;

TEST(prg_mode_0_puts_r6_at_8000_r7_at_a000_and_fixes_the_last_two) {
    auto m = board();

    CHECK(m != nullptr);
    set_bank(*m, 6, 5);
    set_bank(*m, 7, 9);
    CHECK(reads(*m, 0x8000, 5) && reads(*m, 0x9FFF, 0x45));
    CHECK(reads(*m, 0xA000, 9) && reads(*m, 0xBFFF, 0x49));
    CHECK(reads(*m, 0xC000, 30) && reads(*m, 0xDFFF, 0x5E));
    CHECK(reads(*m, 0xE000, 31) && reads(*m, 0xFFFF, 0x5F));
    return true;
}

TEST(prg_mode_1_swaps_8000_and_c000) {
    auto m = board();

    CHECK(m != nullptr);
    set_bank(*m, 6, 5, prg_mode_1);
    set_bank(*m, 7, 9, prg_mode_1);
    CHECK(reads(*m, 0x8000, 30) && reads(*m, 0xC000, 5));
    CHECK(reads(*m, 0xA000, 9) && reads(*m, 0xE000, 31));
    return true;
}

TEST(prg_numbers_use_six_bits_and_wrap_past_the_rom) {
    auto m = board(32, 64);

    CHECK(m != nullptr);
    set_bank(*m, 6, 0xC5);  // the top two bits are not there: 5
    CHECK(reads(*m, 0x8000, 5));
    set_bank(*m, 6, 37);    // 37 % 32
    CHECK(reads(*m, 0x8000, 5));
    return true;
}

TEST(prg_numbers_reach_the_full_six_bits_on_a_512k_rom) {
    auto m = board(64, 64);

    CHECK(m != nullptr);
    set_bank(*m, 6, 37);
    set_bank(*m, 7, 63);
    CHECK(reads(*m, 0x8000, 37) && reads(*m, 0xA000, 63));
    CHECK(reads(*m, 0xC000, 62) && reads(*m, 0xE000, 63));
    return true;
}

TEST(bank_data_goes_to_the_register_the_last_select_named) {
    auto m = board();

    CHECK(m != nullptr);
    m->cpu_write(0x8000, 6);
    m->cpu_write(0x8001, 3);
    m->cpu_write(0x8001, 4);  // the same register again
    CHECK(reads(*m, 0x8000, 4));
    m->cpu_write(0x8000, 7);
    m->cpu_write(0x8001, 8);
    CHECK(reads(*m, 0xA000, 8) && reads(*m, 0x8000, 4));
    return true;
}

/* A register's address is any with the right bit 0 and bits 13-14. */
TEST(registers_decode_bit_0_and_bits_13_and_14_only) {
    auto m = board();

    CHECK(m != nullptr);
    m->cpu_write(0x9FFE, 6);  // an even address in $8000-$9FFF: bank select
    m->cpu_write(0x8FFF, 7);  // an odd one: data
    CHECK(reads(*m, 0x8000, 7));
    return true;
}

TEST(chr_without_inversion_puts_the_2k_banks_low_and_the_1k_banks_high) {
    auto m = board();

    CHECK(m != nullptr);
    set_bank(*m, 0, 10);  // 2 KB: banks 10 and 11
    set_bank(*m, 1, 21);  // low bit ignored: 20 and 21
    for (unsigned r = 2; r < 6; ++r) {
        set_bank(*m, r, static_cast<std::uint8_t>(30 + r));
    }
    CHECK(m->ppu_read(0x0000) == 0x80 + 10 && m->ppu_read(0x07FF) == 0xC0 + 11);
    CHECK(m->ppu_read(0x0400) == 0x80 + 11);
    CHECK(m->ppu_read(0x0800) == 0x80 + 20 && m->ppu_read(0x0FFF) == 0xC0 + 21);
    CHECK(m->ppu_read(0x1000) == 0x80 + 32 && m->ppu_read(0x13FF) == 0xC0 + 32);
    CHECK(m->ppu_read(0x1400) == 0x80 + 33 && m->ppu_read(0x1800) == 0x80 + 34);
    CHECK(m->ppu_read(0x1C00) == 0x80 + 35);
    return true;
}

TEST(chr_inversion_swaps_the_halves) {
    auto m = board();

    CHECK(m != nullptr);
    set_bank(*m, 0, 10, chr_inversion);
    set_bank(*m, 1, 20, chr_inversion);
    for (unsigned r = 2; r < 6; ++r) {
        set_bank(*m, r, static_cast<std::uint8_t>(30 + r), chr_inversion);
    }
    CHECK(m->ppu_read(0x0000) == 0x80 + 32 && m->ppu_read(0x0400) == 0x80 + 33);
    CHECK(m->ppu_read(0x0800) == 0x80 + 34 && m->ppu_read(0x0C00) == 0x80 + 35);
    CHECK(m->ppu_read(0x1000) == 0x80 + 10 && m->ppu_read(0x1400) == 0x80 + 11);
    CHECK(m->ppu_read(0x1800) == 0x80 + 20 && m->ppu_read(0x1FFF) == 0xC0 + 21);
    return true;
}

TEST(chr_ram_is_8k_and_keeps_writes) {
    auto m = board(32, 0);

    CHECK(m != nullptr);
    m->ppu_write(0x0123, 0x5A);
    m->ppu_write(0x1FFF, 0xA5);
    CHECK(m->ppu_read(0x0123) == 0x5A && m->ppu_read(0x1FFF) == 0xA5);
    CHECK(m->ppu_read(0x0124) == 0);
    return true;
}

/* The 8 KB of RAM is eight 1 KB banks: R2 names the one at $1000, and a number past 7 wraps. */
TEST(chr_ram_is_banked_in_eight_1k_banks) {
    auto m = board(32, 0);

    CHECK(m != nullptr);
    set_bank(*m, 2, 5);
    m->ppu_write(0x1000, 0x5A);
    set_bank(*m, 2, 1);
    CHECK(m->ppu_read(0x1000) == 0);
    set_bank(*m, 2, 13);  // 13 wraps to 5
    CHECK(m->ppu_read(0x1000) == 0x5A);
    return true;
}

/* A board of the given mapper: 64 banks of CHR ROM, or the given number. */
std::unique_ptr<qnes::Mmc3> clone(std::uint8_t mapper, std::size_t chr_banks) {
    Cartridge cart = cartridge(32, chr_banks);

    cart.mapper = mapper;
    return qnes::Mmc3::create(std::move(cart));
}

/* Mapper 74: CHR banks 8 and 9 are two 1 KB pages of RAM, and the rest is ROM. */
TEST(mapper_74_puts_ram_in_chr_banks_8_and_9) {
    auto m = clone(74, 64);

    CHECK(m != nullptr);
    set_bank(*m, 2, 8);
    set_bank(*m, 3, 9);
    m->ppu_write(0x1000, 0x11);  // R2 at $1000, R3 at $1400
    m->ppu_write(0x1400, 0x22);
    m->ppu_write(0x17FF, 0x33);
    CHECK(m->ppu_read(0x1000) == 0x11 && m->ppu_read(0x1400) == 0x22);
    CHECK(m->ppu_read(0x17FF) == 0x33);
    set_bank(*m, 2, 9);  // the same page from the other window
    CHECK(m->ppu_read(0x1000) == 0x22);
    set_bank(*m, 2, 7);  // ROM on both sides: a write is lost
    set_bank(*m, 3, 10);
    m->ppu_write(0x1000, 0x55);
    m->ppu_write(0x1400, 0x56);
    CHECK(m->ppu_read(0x1000) == 0x87 && m->ppu_read(0x1400) == 0x8A);
    set_bank(*m, 3, 8);
    CHECK(m->ppu_read(0x1400) == 0x11);  // the RAM kept what it had
    return true;
}

/* Mapper 191: a bank number with bit 7 set is RAM, 2 KB of it, whose page the low bit picks. */
TEST(mapper_191_puts_ram_where_the_bank_number_has_bit_7) {
    auto m = clone(191, 128);

    CHECK(m != nullptr);
    set_bank(*m, 2, 0x80);
    set_bank(*m, 3, 0x81);
    m->ppu_write(0x1000, 0x11);
    m->ppu_write(0x1400, 0x22);
    CHECK(m->ppu_read(0x1000) == 0x11 && m->ppu_read(0x1400) == 0x22);
    set_bank(*m, 2, 0xFF);  // odd: the second page
    CHECK(m->ppu_read(0x1000) == 0x22);
    set_bank(*m, 2, 0x82);  // even: the first page again
    CHECK(m->ppu_read(0x1000) == 0x11);
    set_bank(*m, 2, 0x7F);  // the last ROM bank
    m->ppu_write(0x1000, 0x77);
    CHECK(m->ppu_read(0x1000) == 0xFF);
    return true;
}

TEST(only_mapper_4_has_all_its_chr_as_rom_and_the_clones_need_their_sizes) {
    auto plain = clone(4, 64);

    CHECK(plain != nullptr);
    set_bank(*plain, 2, 8);
    plain->ppu_write(0x1000, 0x55);
    CHECK(plain->ppu_read(0x1000) == 0x88);  // ROM: the write was lost
    CHECK(clone(74, 64) != nullptr && clone(74, 16) != nullptr);
    CHECK(clone(74, 0) == nullptr && clone(191, 0) == nullptr);  // they have CHR ROM
    CHECK(clone(191, 128) != nullptr);
    CHECK(clone(191, 64) == nullptr && clone(191, 256) == nullptr);
    return true;
}

TEST(a000_sets_the_mirroring_unless_the_board_is_four_screen) {
    auto m = board();
    Cartridge four = cartridge(32, 64);

    four.mirroring = Mirroring::four_screen;
    auto fs = qnes::Mmc3::create(four);

    CHECK(m != nullptr && fs != nullptr);
    CHECK(m->mirroring() == Mirroring::vertical);  // the header's until written
    m->cpu_write(0xA000, 1);
    CHECK(m->mirroring() == Mirroring::horizontal);
    m->cpu_write(0xBFFE, 0);
    CHECK(m->mirroring() == Mirroring::vertical);
    fs->cpu_write(0xA000, 1);
    CHECK(fs->mirroring() == Mirroring::four_screen);
    return true;
}

TEST(prg_ram_has_an_enable_and_a_write_protect_bit) {
    auto m = board();

    CHECK(m != nullptr);
    CHECK(reads(*m, 0x6000, 0));  // on at power-on
    m->cpu_write(0x6000, 0x11);
    CHECK(reads(*m, 0x6000, 0x11));
    m->cpu_write(0xA001, 0xC0);  // enabled, write protected
    m->cpu_write(0x6000, 0x22);
    CHECK(reads(*m, 0x6000, 0x11));
    m->cpu_write(0xA001, 0x40);  // disabled
    CHECK(!m->cpu_read(0x6000).has_value());
    m->cpu_write(0xA001, 0x80);  // enabled again, writable
    CHECK(reads(*m, 0x6000, 0x11));
    m->cpu_write(0x7FFF, 0x33);
    CHECK(reads(*m, 0x7FFF, 0x33));
    CHECK(!m->cpu_read(0x5FFF).has_value());
    return true;
}

TEST(a_board_with_a_battery_saves_and_loads_its_ram) {
    Cartridge cart = cartridge(32, 64);

    cart.battery = true;
    auto m = qnes::Mmc3::create(cart);
    auto plain = board();

    CHECK(m != nullptr && plain != nullptr);
    m->cpu_write(0x6001, 0x77);
    const std::vector<std::uint8_t> saved = m->save_ram();

    CHECK(saved.size() == 8192 && saved[1] == 0x77);
    CHECK(m->load_ram(saved) && !m->load_ram({}));
    CHECK(plain->save_ram().empty() && !plain->load_ram(saved));
    return true;
}

/* The IRQ counter. A scanline is A12 low then high, 12 dots apart (more than the filter's 9). */

struct Beam {
    std::uint64_t dot = 100;
};

void scanline(Mapper& m, Beam& beam) {
    m.ppu_address(0x0000, beam.dot);
    m.ppu_address(0x1000, beam.dot + 12);
    beam.dot += 100;
}

/* Clocks until the IRQ is asserted; the number of clocks, or 0 if 300 give none. */
unsigned clocks_to_irq(Mapper& m, Beam& beam) {
    for (unsigned n = 1; n <= 300; ++n) {
        scanline(m, beam);
        if (m.irq_asserted()) {
            return n;
        }
    }
    return 0;
}

TEST(a_latch_of_n_gives_an_irq_on_the_n_plus_1_th_clock) {
    for (unsigned n : {1U, 2U, 5U, 255U}) {
        auto m = board();
        Beam beam;

        CHECK(m != nullptr);
        m->cpu_write(0xC000, static_cast<std::uint8_t>(n));
        m->cpu_write(0xE001, 0);
        CHECK(clocks_to_irq(*m, beam) == n + 1);
    }
    return true;
}

TEST(the_counter_reloads_after_zero_and_the_irq_repeats_each_period_once_acknowledged) {
    auto m = board();
    Beam beam;

    CHECK(m != nullptr);
    m->cpu_write(0xC000, 3);
    m->cpu_write(0xE001, 0);
    CHECK(clocks_to_irq(*m, beam) == 4);
    m->cpu_write(0xE000, 0);  // acknowledge (and disable)
    CHECK(!m->irq_asserted());
    m->cpu_write(0xE001, 0);
    CHECK(clocks_to_irq(*m, beam) == 4);  // 0 reloads on the next clock, then 3 more
    return true;
}

TEST(a_latch_of_0_gives_an_irq_at_every_clock) {
    auto m = board();
    Beam beam;

    CHECK(m != nullptr);
    m->cpu_write(0xC000, 0);
    m->cpu_write(0xE001, 0);
    CHECK(clocks_to_irq(*m, beam) == 1);
    m->cpu_write(0xE000, 0);
    m->cpu_write(0xE001, 0);
    CHECK(clocks_to_irq(*m, beam) == 1);
    return true;
}

/* NES 2.0 submapper 4 (Sharp MMC3A, NEC): the IRQ is for a counter that changes to 0, so a latch of
 * 0 gives the one that a $C001 reload makes, and a counter that is already 0 gives none. */
std::unique_ptr<qnes::Mmc3> old_board() {
    qnes::Cartridge cart = cartridge(32, 64);

    cart.submapper = 4;
    return qnes::Mmc3::create(std::move(cart));
}

TEST(with_the_old_irq_a_latch_of_0_gives_one_irq_after_a_c001_reload) {
    auto m = old_board();
    Beam beam;

    CHECK(m != nullptr);
    m->cpu_write(0xC000, 0);
    m->cpu_write(0xE001, 0);
    scanline(*m, beam);  // the counter is 0 from power-on, and reloads 0: no change
    CHECK(!m->irq_asserted());
    m->cpu_write(0xC001, 0);
    scanline(*m, beam);  // the forced reload takes it from not 0 to 0
    CHECK(m->irq_asserted());
    m->cpu_write(0xE000, 0);
    m->cpu_write(0xE001, 0);
    CHECK(clocks_to_irq(*m, beam) == 0);  // and no more, line after line
    return true;
}

TEST(with_the_old_irq_a_latch_of_n_still_gives_an_irq_on_the_n_plus_1_th_clock) {
    for (unsigned n : {1U, 2U, 5U, 255U}) {
        auto m = old_board();
        Beam beam;

        CHECK(m != nullptr);
        m->cpu_write(0xC000, static_cast<std::uint8_t>(n));
        m->cpu_write(0xE001, 0);
        CHECK(clocks_to_irq(*m, beam) == n + 1);
    }
    return true;
}

/* The same $C001 sequence on the new behavior, which has no such rule: an IRQ at every clock. */
TEST(with_the_new_irq_the_same_sequence_gives_an_irq_every_clock) {
    auto m = board();
    Beam beam;

    CHECK(m != nullptr);
    m->cpu_write(0xC000, 0);
    m->cpu_write(0xE001, 0);
    scanline(*m, beam);
    CHECK(m->irq_asserted());
    m->cpu_write(0xE000, 0);
    m->cpu_write(0xE001, 0);
    CHECK(clocks_to_irq(*m, beam) == 1);
    return true;
}

TEST(the_irq_stays_asserted_until_e000_and_only_e000_clears_it) {
    auto m = board();
    Beam beam;

    CHECK(m != nullptr);
    m->cpu_write(0xC000, 1);
    m->cpu_write(0xE001, 0);
    CHECK(clocks_to_irq(*m, beam) == 2);
    for (unsigned i = 0; i < 5; ++i) {
        scanline(*m, beam);
        CHECK(m->irq_asserted());
    }
    m->cpu_write(0xE001, 0);  // enabling again does not clear it
    CHECK(m->irq_asserted());
    m->cpu_write(0xC001, 0);
    CHECK(m->irq_asserted());
    m->cpu_write(0xE000, 0);
    CHECK(!m->irq_asserted());
    for (unsigned i = 0; i < 10; ++i) {  // disabled by that write: the counter passes 0 quietly
        scanline(*m, beam);
        CHECK(!m->irq_asserted());
    }
    return true;
}

TEST(a_counter_that_hits_zero_while_disabled_raises_nothing_but_keeps_counting) {
    auto m = board();
    Beam beam;

    CHECK(m != nullptr);
    m->cpu_write(0xC000, 2);
    for (unsigned i = 0; i < 3; ++i) {  // reload to 2, then 1, then 0: disabled
        scanline(*m, beam);
    }
    CHECK(!m->irq_asserted());
    m->cpu_write(0xE001, 0);
    CHECK(!m->irq_asserted());
    CHECK(clocks_to_irq(*m, beam) == 3);  // the clock after 0 reloads: 2, 1, 0
    return true;
}

TEST(c001_clears_the_counter_so_the_next_clock_reloads_the_latch) {
    auto m = board();
    Beam beam;

    CHECK(m != nullptr);
    m->cpu_write(0xC000, 4);
    m->cpu_write(0xE001, 0);
    scanline(*m, beam);  // reload: 4
    scanline(*m, beam);  // 3
    m->cpu_write(0xC001, 0);
    CHECK(clocks_to_irq(*m, beam) == 5);  // reload to 4, then 3, 2, 1, 0
    return true;
}

TEST(c000_does_not_touch_the_counter_until_the_next_reload) {
    auto m = board();
    Beam beam;

    CHECK(m != nullptr);
    m->cpu_write(0xC000, 4);
    m->cpu_write(0xE001, 0);
    scanline(*m, beam);  // reload: 4
    m->cpu_write(0xC000, 1);
    CHECK(clocks_to_irq(*m, beam) == 4);  // 3, 2, 1, 0 still
    return true;
}

TEST(a_rise_needs_a12_to_have_been_low_for_9_dots) {
    auto m = board();

    CHECK(m != nullptr);
    m->cpu_write(0xC000, 0);
    m->cpu_write(0xE001, 0);
    m->ppu_address(0x1000, 50);  // a rise from the power-on low: it counts
    CHECK(m->irq_asserted());
    m->cpu_write(0xE000, 0);
    m->cpu_write(0xE001, 0);
    m->ppu_address(0x0000, 100);
    m->ppu_address(0x1000, 108);  // 8 dots low: too short
    CHECK(!m->irq_asserted());
    m->ppu_address(0x0000, 200);
    m->ppu_address(0x1000, 209);  // 9: enough
    CHECK(m->irq_asserted());
    return true;
}

/* A dot count behind the fall (a state file can say so; play never does) is not nine dots low. */
TEST(a_rise_dated_before_its_fall_is_not_a_clock) {
    auto m = board();

    CHECK(m != nullptr);
    m->cpu_write(0xC000, 0);
    m->cpu_write(0xE001, 0);
    m->ppu_address(0x1000, 20);  // a rise from the power-on low: it counts
    m->cpu_write(0xE000, 0);     // acknowledged
    m->cpu_write(0xE001, 0);
    m->ppu_address(0x0000, 500);  // the fall
    m->ppu_address(0x1000, 100);  // a rise "before" it
    CHECK(!m->irq_asserted());
    return true;
}

TEST(a12_staying_high_or_low_does_not_clock_and_only_rises_do) {
    auto m = board();

    CHECK(m != nullptr);
    m->cpu_write(0xC000, 0);
    m->cpu_write(0xE001, 0);
    for (std::uint64_t dot = 100; dot < 300; dot += 2) {
        m->ppu_address(0x0000, dot);  // low, again and again
    }
    CHECK(!m->irq_asserted());
    m->ppu_address(0x1000, 300);  // a rise
    CHECK(m->irq_asserted());
    m->cpu_write(0xE000, 0);
    for (std::uint64_t dot = 400; dot < 500; dot += 2) {
        m->ppu_address(0x1ABC, dot);  // high, again and again: no more rises
    }
    m->cpu_write(0xE001, 0);
    CHECK(!m->irq_asserted());
    return true;
}

TEST(the_counter_sees_pattern_addresses_and_nametable_addresses_alike) {
    auto m = board();

    CHECK(m != nullptr);
    m->cpu_write(0xC000, 0);
    m->cpu_write(0xE001, 0);
    m->ppu_address(0x2000, 100);  // a nametable fetch is A12 low
    m->ppu_address(0x1000, 120);
    CHECK(m->irq_asserted());
    return true;
}

/* The PPU's own fetches, with the sprites on the upper pattern table and the background on the
 * lower: one clock a line, in the sprite fetches (dots 257 to 320). */
/* A console on a board whose program, at $E000, is JMP $E000: only the test writes registers. */
std::unique_ptr<qnes::Console> idle_console(qnes::Mapper*& mapper_out) {
    Cartridge cart = cartridge(32, 64);
    const std::size_t last = cart.prg.size() - 8192;

    std::fill(cart.prg.begin() + static_cast<std::ptrdiff_t>(last), cart.prg.end(), 0xEA);
    const std::uint8_t jump[] = {0x4C, 0x00, 0xE0};
    const auto start = cart.prg.begin() + static_cast<std::ptrdiff_t>(last);

    std::copy(std::begin(jump), std::end(jump), start);
    const std::uint8_t vectors[] = {0x00, 0xE0, 0x00, 0xE0, 0x00, 0xE0};  // NMI, reset, IRQ

    std::copy(std::begin(vectors), std::end(vectors), cart.prg.end() - 6);
    auto owned = qnes::Mmc3::create(std::move(cart));

    mapper_out = owned.get();
    auto console = std::make_unique<qnes::Console>(std::move(owned));

    console->ppu().end_write_ignore();  // the tests write the PPU's registers at once
    return console;
}

TEST(rendering_with_sprites_at_1000_clocks_once_a_line_near_dot_260) {
    Mapper* board_ptr = nullptr;
    auto owned = idle_console(board_ptr);
    qnes::Console& console = *owned;
    const Mapper& mapper = *board_ptr;
    qnes::Ppu& ppu = console.ppu();

    ppu.write_register(0, 0x08);  // sprites at $1000, the background at $0000
    ppu.write_register(1, 0x18);  // both on
    console.bus().write(0xC000, 5, qnes::Access::data);
    console.bus().write(0xC001, 0, qnes::Access::data);
    console.bus().write(0xE001, 0, qnes::Access::data);

    unsigned guard = 0;

    while (!mapper.irq_asserted() && ++guard < 100000) {
        (void)console.tick();
    }
    CHECK(guard < 100000);
    CHECK(ppu.scanline() == 5 && ppu.dot() >= 258 && ppu.dot() <= 266);
    return true;
}

TEST(the_irq_reaches_the_cpu_through_the_console) {
    Mapper* board_ptr = nullptr;
    auto owned = idle_console(board_ptr);
    qnes::Console& console = *owned;
    Mapper& mapper = *board_ptr;

    console.bus().write(0xC000, 0, qnes::Access::data);
    console.bus().write(0xE001, 0, qnes::Access::data);
    mapper.ppu_address(0x0000, 1);
    mapper.ppu_address(0x1000, 20);
    (void)console.tick();
    CHECK(!console.cpu().snapshot().irq);  // the CPU sees the line a cycle late
    (void)console.tick();
    CHECK(console.cpu().snapshot().irq);
    return true;
}

/* A write of $2006 puts v on the address bus; a rise in A12 there counts (outside rendering). */
TEST(a_2006_write_that_raises_a12_clocks_the_counter) {
    Mapper* board_ptr = nullptr;
    auto owned = idle_console(board_ptr);
    qnes::Console& console = *owned;

    console.bus().write(0xC000, 0, qnes::Access::data);
    console.bus().write(0xE001, 0, qnes::Access::data);
    console.ppu().write_register(6, 0x00);
    console.ppu().write_register(6, 0x00);
    for (unsigned i = 0; i < 10; ++i) {
        (void)console.tick();
    }
    CHECK(!board_ptr->irq_asserted());
    console.ppu().write_register(6, 0x10);
    console.ppu().write_register(6, 0x00);
    CHECK(board_ptr->irq_asserted());
    return true;
}

TEST(mmc3_refuses_other_images) {
    Cartridge other = cartridge(32, 64);

    other.mapper = 1;
    CHECK(qnes::Mmc3::create(other) == nullptr);
    CHECK(qnes::Mmc3::create(cartridge(1, 64)) == nullptr);  // 8 KB of PRG
    CHECK(qnes::Mmc3::create(cartridge(32, 0)) != nullptr);  // CHR RAM is fine
    return true;
}

}  // namespace
