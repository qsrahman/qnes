/* MMC1, driven through the Mapper interface. */
#include <console.h>
#include <mmc1.h>

#include <cstdint>
#include <memory>
#include <vector>

#include "test_common.h"

namespace {

using qnes::Cartridge;
using qnes::Mapper;
using qnes::Mirroring;

/* 16 KB PRG banks whose bytes are the bank's number (0x40 + number but for byte 0, which is the
 * number), and CHR in 4 KB banks of 0x80 + number. */
Cartridge cartridge(std::size_t prg_banks, std::size_t chr_banks_4k) {
    Cartridge cart;

    cart.mapper = 1;
    for (std::size_t bank = 0; bank < prg_banks; ++bank) {
        for (std::size_t i = 0; i < 16384; ++i) {
            cart.prg.push_back(static_cast<std::uint8_t>(i == 0 ? bank : 0x40 + bank));
        }
    }
    cart.chr_ram = chr_banks_4k == 0;
    for (std::size_t bank = 0; bank < chr_banks_4k; ++bank) {
        cart.chr.insert(cart.chr.end(), 4096, static_cast<std::uint8_t>(0x80 + bank));
    }
    return cart;
}

bool reads(Mapper& mapper, std::uint16_t address, std::uint8_t expected) {
    const auto value = mapper.cpu_read(address);

    return value.has_value() && *value == expected;
}

/* Five writes of value's bits, low first, a cycle apart (and two apart, so none is "consecutive"),
 * the last at the address that names the register. */
void load(Mapper& mapper, std::uint16_t address, std::uint8_t value) {
    for (unsigned i = 0; i < 5; ++i) {
        mapper.cpu_write(address, static_cast<std::uint8_t>((value >> i) & 1U));
        mapper.cpu_cycle();
        mapper.cpu_cycle();
    }
}

constexpr std::uint16_t control = 0x8000;
constexpr std::uint16_t chr0 = 0xA000;
constexpr std::uint16_t chr1 = 0xC000;
constexpr std::uint16_t prg = 0xE000;

TEST(it_starts_with_the_last_bank_fixed_at_c000) {
    auto board = qnes::Mmc1::create(cartridge(8, 0));

    CHECK(board != nullptr);
    CHECK(reads(*board, 0xC000, 7) && reads(*board, 0xFFFF, 0x47));
    CHECK(reads(*board, 0x8000, 0));
    return true;
}

/* A register changes on the fifth write and not before; the bits go in low first. */
TEST(a_register_loads_on_the_fifth_write_low_bit_first) {
    auto board = qnes::Mmc1::create(cartridge(16, 0));

    CHECK(board != nullptr);
    for (unsigned i = 0; i < 4; ++i) {
        board->cpu_write(prg, 1);  // 1, 1, 1, 1
        board->cpu_cycle();
        board->cpu_cycle();
        CHECK(reads(*board, 0x8000, 0));
    }
    board->cpu_write(prg, 0);  // then 0: 0b01111
    CHECK(reads(*board, 0x8000, 15));
    load(*board, prg, 0x02);  // 0b00010: a high bit last would give 8
    CHECK(reads(*board, 0x8000, 2));
    return true;
}

/* Bits 14-13 of the fifth write's address name the register; the earlier writes' do not matter. */
TEST(the_address_of_the_fifth_write_names_the_register) {
    auto board = qnes::Mmc1::create(cartridge(8, 8));

    CHECK(board != nullptr);
    load(*board, control, 0x10);  // 4 KB CHR mode, PRG mode 0
    for (unsigned i = 0; i < 4; ++i) {
        board->cpu_write(prg, 1);
        board->cpu_cycle();
        board->cpu_cycle();
    }
    board->cpu_write(chr1, 1);  // the fifth, to CHR bank 1: 0b11111 = 31, 7 of 8
    CHECK(board->ppu_read(0x1000) == 0x87);
    CHECK(reads(*board, 0x8000, 0));  // the PRG register was not the one loaded
    board->cpu_cycle();
    board->cpu_cycle();
    load(*board, chr0, 3);
    CHECK(board->ppu_read(0x0000) == 0x83 && board->ppu_read(0x1000) == 0x87);
    return true;
}

TEST(a_write_with_bit_7_empties_the_shift_register_and_sets_prg_mode_3) {
    auto board = qnes::Mmc1::create(cartridge(8, 0));

    CHECK(board != nullptr);
    load(*board, control, 0x00);  // PRG mode 0
    CHECK(reads(*board, 0xC000, 1));
    for (unsigned i = 0; i < 3; ++i) {  // three bits of a register
        board->cpu_write(prg, 1);
        board->cpu_cycle();
        board->cpu_cycle();
    }
    board->cpu_write(0x8000, 0x80);
    board->cpu_cycle();
    board->cpu_cycle();
    CHECK(reads(*board, 0xC000, 7));  // mode 3 again: the control was ORed with $0C
    load(*board, prg, 2);             // five more make the value, not two
    CHECK(reads(*board, 0x8000, 2));
    return true;
}

TEST(a_reset_leaves_the_mirroring_and_chr_mode_alone) {
    auto board = qnes::Mmc1::create(cartridge(8, 8));

    CHECK(board != nullptr);
    load(*board, control, 0x13);  // 4 KB CHR, PRG mode 0, horizontal
    board->cpu_write(0xFFFF, 0x80);
    CHECK(board->mirroring() == Mirroring::horizontal);
    load(*board, chr1, 5);
    CHECK(board->ppu_read(0x1000) == 0x85);  // still the 4 KB mode
    return true;
}

TEST(prg_modes_0_and_1_switch_32k_and_ignore_the_low_bit) {
    auto board = qnes::Mmc1::create(cartridge(8, 0));

    CHECK(board != nullptr);
    for (unsigned mode : {0U, 1U}) {
        load(*board, control, static_cast<std::uint8_t>(mode << 2));
        load(*board, prg, 5);
        CHECK(reads(*board, 0x8000, 4) && reads(*board, 0xBFFF, 0x44));
        CHECK(reads(*board, 0xC000, 5) && reads(*board, 0xFFFF, 0x45));
        load(*board, prg, 6);
        CHECK(reads(*board, 0x8000, 6) && reads(*board, 0xC000, 7));
    }
    return true;
}

TEST(prg_mode_2_fixes_the_first_bank_and_switches_c000) {
    auto board = qnes::Mmc1::create(cartridge(8, 0));

    CHECK(board != nullptr);
    load(*board, control, 2 << 2);
    load(*board, prg, 5);
    CHECK(reads(*board, 0x8000, 0) && reads(*board, 0xC000, 5));
    return true;
}

TEST(prg_mode_3_fixes_the_last_bank_and_switches_8000) {
    auto board = qnes::Mmc1::create(cartridge(8, 0));

    CHECK(board != nullptr);
    load(*board, control, 3 << 2);
    load(*board, prg, 5);
    CHECK(reads(*board, 0x8000, 5) && reads(*board, 0xC000, 7));
    load(*board, prg, 11);  // 11 % 8
    CHECK(reads(*board, 0x8000, 3));
    return true;
}

TEST(the_control_register_sets_the_mirroring) {
    auto board = qnes::Mmc1::create(cartridge(2, 0));

    CHECK(board != nullptr);
    load(*board, control, 0);
    CHECK(board->mirroring() == Mirroring::single_low);
    load(*board, control, 1);
    CHECK(board->mirroring() == Mirroring::single_high);
    load(*board, control, 2);
    CHECK(board->mirroring() == Mirroring::vertical);
    load(*board, control, 3);
    CHECK(board->mirroring() == Mirroring::horizontal);
    return true;
}

TEST(chr_8k_mode_uses_bank_0_with_its_low_bit_ignored) {
    auto board = qnes::Mmc1::create(cartridge(2, 8));

    CHECK(board != nullptr);
    load(*board, control, 0x00);
    load(*board, chr0, 3);
    CHECK(board->ppu_read(0x0000) == 0x82 && board->ppu_read(0x1000) == 0x83);
    load(*board, chr1, 6);  // not used in this mode
    CHECK(board->ppu_read(0x1000) == 0x83);
    load(*board, chr0, 10);  // 10 % 8 = 2
    CHECK(board->ppu_read(0x0FFF) == 0x82 && board->ppu_read(0x1FFF) == 0x83);
    return true;
}

TEST(chr_4k_mode_has_two_banks) {
    auto board = qnes::Mmc1::create(cartridge(2, 8));

    CHECK(board != nullptr);
    load(*board, control, 0x10);
    load(*board, chr0, 3);
    load(*board, chr1, 6);
    CHECK(board->ppu_read(0x0000) == 0x83 && board->ppu_read(0x0FFF) == 0x83);
    CHECK(board->ppu_read(0x1000) == 0x86 && board->ppu_read(0x1FFF) == 0x86);
    return true;
}

TEST(chr_ram_is_8k_in_either_mode_and_writes_follow_the_banks) {
    auto board = qnes::Mmc1::create(cartridge(2, 0));

    CHECK(board != nullptr);
    board->ppu_write(0x0123, 0x11);
    board->ppu_write(0x1123, 0x22);
    CHECK(board->ppu_read(0x0123) == 0x11 && board->ppu_read(0x1123) == 0x22);
    load(*board, control, 0x10);  // 4 KB mode: both windows onto the same bank
    load(*board, chr0, 1);
    load(*board, chr1, 1);
    CHECK(board->ppu_read(0x0123) == 0x22 && board->ppu_read(0x1123) == 0x22);
    board->ppu_write(0x0123, 0x33);
    CHECK(board->ppu_read(0x1123) == 0x33);
    return true;
}

TEST(prg_ram_is_8k_at_6000_and_nothing_is_below) {
    auto board = qnes::Mmc1::create(cartridge(2, 0));

    CHECK(board != nullptr);
    CHECK(reads(*board, 0x6000, 0) && reads(*board, 0x7FFF, 0));
    board->cpu_write(0x6000, 0x5A);
    board->cpu_write(0x7FFF, 0xA5);
    CHECK(reads(*board, 0x6000, 0x5A) && reads(*board, 0x7FFF, 0xA5));
    CHECK(!board->cpu_read(0x5FFF).has_value());
    return true;
}

/* A write on the cycle after another is ignored (but for the reset). */
TEST(a_write_on_the_next_cycle_is_ignored) {
    auto board = qnes::Mmc1::create(cartridge(16, 0));

    CHECK(board != nullptr);
    board->cpu_write(prg, 1);  // bit 0 = 1
    board->cpu_cycle();
    board->cpu_write(prg, 1);  // consecutive: dropped
    board->cpu_cycle();
    board->cpu_write(prg, 1);  // consecutive to the dropped one: dropped too
    board->cpu_cycle();
    board->cpu_cycle();
    for (unsigned bit : {0U, 0U, 0U}) {  // bits 1 to 3
        board->cpu_write(prg, static_cast<std::uint8_t>(bit));
        board->cpu_cycle();
        board->cpu_cycle();
    }
    CHECK(reads(*board, 0x8000, 0));  // four writes counted, not yet loaded
    board->cpu_write(prg, 0);         // bit 4
    CHECK(reads(*board, 0x8000, 1));
    return true;
}

TEST(a_reset_on_the_next_cycle_is_not_ignored) {
    auto board = qnes::Mmc1::create(cartridge(8, 0));

    CHECK(board != nullptr);
    load(*board, control, 0x00);
    board->cpu_write(prg, 1);
    board->cpu_cycle();
    board->cpu_write(0x8000, 0x80);  // right after: still a reset
    board->cpu_cycle();
    board->cpu_cycle();
    CHECK(reads(*board, 0xC000, 7));  // mode 3
    load(*board, prg, 2);
    CHECK(reads(*board, 0x8000, 2));
    return true;
}

TEST(a_512k_rom_takes_its_outer_half_from_chr_bank_0_bit_4) {
    auto board = qnes::Mmc1::create(cartridge(32, 0));

    CHECK(board != nullptr);
    CHECK(reads(*board, 0x8000, 0) && reads(*board, 0xC000, 15));
    load(*board, chr0, 0x10);
    CHECK(reads(*board, 0x8000, 16) && reads(*board, 0xC000, 31));  // the fixed bank follows
    load(*board, prg, 3);
    CHECK(reads(*board, 0x8000, 19));
    load(*board, chr0, 0x00);
    CHECK(reads(*board, 0x8000, 3));
    return true;
}

TEST(prg_mode_2_on_a_512k_rom_fixes_the_first_bank_of_the_chosen_half) {
    auto board = qnes::Mmc1::create(cartridge(32, 0));

    CHECK(board != nullptr);
    load(*board, control, 2 << 2);
    load(*board, prg, 5);
    CHECK(reads(*board, 0x8000, 0) && reads(*board, 0xC000, 5));
    load(*board, chr0, 0x10);
    CHECK(reads(*board, 0x8000, 16) && reads(*board, 0xC000, 21));
    return true;
}

/* A board that only counts the cycles the console reports. */
class CountingBoard final : public Mapper {
public:
    std::optional<std::uint8_t> cpu_read(std::uint16_t address) override {
        return address >= 0x8000 ? std::optional<std::uint8_t>(address == 0xFFFC ? 0x00 : 0x80)
                                 : std::nullopt;
    }
    void cpu_write(std::uint16_t, std::uint8_t) override {}
    void cpu_cycle() override { ++cycles; }
    std::uint8_t ppu_read(std::uint16_t) override { return 0; }
    void ppu_write(std::uint16_t, std::uint8_t) override {}
    Mirroring mirroring() const override { return Mirroring::horizontal; }
    void state(qnes::StateIo&) override {}

    unsigned cycles = 0;
};

TEST(the_console_reports_every_cpu_cycle_to_the_board) {
    auto counting = std::make_unique<CountingBoard>();
    const CountingBoard& board = *counting;
    qnes::Console console(std::move(counting));

    for (unsigned i = 1; i <= 50; ++i) {
        (void)console.tick();
        CHECK(board.cycles == i);
    }
    return true;
}

Cartridge with_battery(Cartridge cart) {
    cart.battery = true;
    return cart;
}

TEST(a_battery_board_saves_its_prg_ram_and_loads_it_back) {
    auto board = qnes::Mmc1::create(with_battery(cartridge(2, 0)));

    CHECK(board != nullptr);
    board->cpu_write(0x6000, 0x11);
    board->cpu_write(0x7FFF, 0x22);
    const std::vector<std::uint8_t> saved = board->save_ram();

    CHECK(saved.size() == 8192 && saved[0] == 0x11 && saved[8191] == 0x22 && saved[1] == 0);

    auto other = qnes::Mmc1::create(with_battery(cartridge(2, 0)));

    CHECK(other != nullptr && other->load_ram(saved));
    CHECK(reads(*other, 0x6000, 0x11) && reads(*other, 0x7FFF, 0x22) && reads(*other, 0x6001, 0));
    return true;
}

TEST(load_ram_refuses_bytes_of_the_wrong_size_and_changes_nothing) {
    auto board = qnes::Mmc1::create(with_battery(cartridge(2, 0)));

    CHECK(board != nullptr);
    board->cpu_write(0x6000, 0x33);
    CHECK(!board->load_ram(std::vector<std::uint8_t>(8191, 0xFF)));
    CHECK(!board->load_ram(std::vector<std::uint8_t>(8193, 0xFF)));
    CHECK(!board->load_ram({}));
    CHECK(reads(*board, 0x6000, 0x33) && reads(*board, 0x6001, 0));
    return true;
}

TEST(a_board_without_a_battery_has_nothing_to_save) {
    auto board = qnes::Mmc1::create(cartridge(2, 0));

    CHECK(board != nullptr);
    board->cpu_write(0x6000, 0x44);
    CHECK(board->save_ram().empty());
    CHECK(!board->load_ram(std::vector<std::uint8_t>(8192, 0xFF)));
    CHECK(reads(*board, 0x6000, 0x44));

    Cartridge uxrom = with_battery(cartridge(2, 0));  // a board with no RAM to keep, flag or not

    uxrom.mapper = 2;
    auto latch = qnes::make_mapper(uxrom);

    CHECK(latch != nullptr && latch->save_ram().empty() && !latch->load_ram({}));
    return true;
}

TEST(the_console_passes_the_battery_ram_through) {
    qnes::Console console(qnes::Mmc1::create(with_battery(cartridge(2, 0))));
    std::vector<std::uint8_t> bytes(8192, 0);

    bytes[5] = 0x77;
    CHECK(console.load_ram(bytes));
    CHECK(console.bus().peek(0x6005) == 0x77);
    CHECK(console.save_ram() == bytes);
    return true;
}

TEST(mmc1_refuses_other_images) {
    Cartridge other = cartridge(8, 0);

    other.mapper = 2;
    CHECK(qnes::Mmc1::create(other) == nullptr);
    CHECK(qnes::Mmc1::create(cartridge(1, 0)) == nullptr);   // 16 KB of PRG
    CHECK(qnes::Mmc1::create(cartridge(64, 0)) == nullptr);  // 1 MB
    CHECK(qnes::Mmc1::create(cartridge(2, 2)) != nullptr);

    Cartridge small_chr = cartridge(2, 1);  // 4 KB of CHR: fewer banks than the board indexes
    small_chr.chr.resize(2048);
    CHECK(qnes::Mmc1::create(small_chr) == nullptr);
    Cartridge odd_prg = cartridge(2, 2);  // 40000 bytes: not 16 KB banks
    odd_prg.prg.resize(40000);
    CHECK(qnes::Mmc1::create(odd_prg) == nullptr);
    CHECK(qnes::Mmc1::create(cartridge(24, 0)) == nullptr);  // 384 KB: neither 256 nor 512
    CHECK(qnes::Mmc1::create(cartridge(16, 0)) != nullptr);  // 256 KB
    CHECK(qnes::Mmc1::create(cartridge(32, 0)) != nullptr);  // 512 KB
    return true;
}

}  // namespace
