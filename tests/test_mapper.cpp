/* NROM, driven only through the Mapper interface. */
#include <mapper.h>
#include <nrom.h>

#include <array>
#include <cstdint>
#include <random>

#include "test_common.h"

namespace {

using qnes::Cartridge;
using qnes::Mapper;
using qnes::Mirroring;
using qnes::Nrom;

/*
 * 251 is prime and does not divide 16384, so a PRG byte and the one 16 KB further on always differ,
 * and a wrong mirror shows.
 */
std::uint8_t prg_byte(std::size_t i) {
    return static_cast<std::uint8_t>(i % 251);
}

std::uint8_t chr_byte(std::size_t i) {
    return static_cast<std::uint8_t>(0x80 + i % 127);
}

Cartridge cartridge(std::size_t prg_size, bool chr_ram) {
    Cartridge cart;

    for (std::size_t i = 0; i < prg_size; ++i) {
        cart.prg.push_back(prg_byte(i));
    }
    cart.chr_ram = chr_ram;
    for (std::size_t i = 0; i < (chr_ram ? 0U : 8192U); ++i) {
        cart.chr.push_back(chr_byte(i));
    }
    cart.mirroring = Mirroring::vertical;
    return cart;
}

bool read(Mapper& mapper, std::uint16_t address, std::uint8_t expected) {
    const auto value = mapper.cpu_read(address);

    return value.has_value() && *value == expected;
}

TEST(prg_32k_is_mapped_straight) {
    auto nrom = Nrom::create(cartridge(32768, false));

    CHECK(nrom != nullptr);
    CHECK(prg_byte(0) != prg_byte(0x4000));
    CHECK(read(*nrom, 0x8000, prg_byte(0)));
    CHECK(read(*nrom, 0xBFFF, prg_byte(0x3FFF)));
    CHECK(read(*nrom, 0xC000, prg_byte(0x4000)));
    CHECK(read(*nrom, 0xFFFF, prg_byte(0x7FFF)));
    return true;
}

TEST(prg_16k_repeats_in_the_upper_half) {
    auto nrom = Nrom::create(cartridge(16384, false));

    CHECK(nrom != nullptr);
    for (std::uint16_t offset = 0; offset < 0x4000;
         offset = static_cast<std::uint16_t>(offset + 0x3FD)) {
        CHECK(read(*nrom, static_cast<std::uint16_t>(0x8000 + offset), prg_byte(offset)));
        CHECK(read(*nrom, static_cast<std::uint16_t>(0xC000 + offset), prg_byte(offset)));
    }
    /* The vectors at the end of the address space are the last bytes of the one bank. */
    CHECK(read(*nrom, 0xFFFC, prg_byte(0x3FFC)));
    CHECK(read(*nrom, 0xFFFF, prg_byte(0x3FFF)));
    return true;
}

TEST(below_the_prg_the_board_drives_nothing) {
    auto nrom = Nrom::create(cartridge(32768, false));

    CHECK(nrom != nullptr);
    const std::array<std::uint16_t, 3> addresses = {0x4020, 0x5000, 0x5FFF};

    for (const std::uint16_t address : addresses) {
        CHECK(!nrom->cpu_read(address).has_value());
    }
    return true;
}

TEST(writes_to_the_prg_rom_change_nothing) {
    auto nrom = Nrom::create(cartridge(32768, false));

    CHECK(nrom != nullptr);
    for (const std::uint16_t address : std::array<std::uint16_t, 3>{0x8000, 0xBFFF, 0xFFFF}) {
        const auto before = nrom->cpu_read(address);

        CHECK(before.has_value());
        nrom->cpu_write(address, static_cast<std::uint8_t>(*before ^ 0xFF));
        CHECK(nrom->cpu_read(address) == before);
    }
    /* A write below the PRG RAM does not make the board start answering there either. */
    nrom->cpu_write(0x5FFF, 0x42);
    CHECK(!nrom->cpu_read(0x5FFF).has_value());
    return true;
}

/* The PRG RAM is 8 KB at $6000, zero at start, and touches neither its neighbours nor the ROM. */
TEST(prg_ram_is_eight_kilobytes_at_6000) {
    auto nrom = Nrom::create(cartridge(32768, false));

    CHECK(nrom != nullptr);
    const auto rom_first = nrom->cpu_read(0x8000);

    CHECK(nrom->cpu_read(0x6000) == 0 && nrom->cpu_read(0x7FFF) == 0);
    for (unsigned address = 0x6000; address < 0x8000; ++address) {
        nrom->cpu_write(static_cast<std::uint16_t>(address),
                        static_cast<std::uint8_t>(address ^ 0x5A));
    }
    for (unsigned address = 0x6000; address < 0x8000; ++address) {
        CHECK(nrom->cpu_read(static_cast<std::uint16_t>(address)) ==
              static_cast<std::uint8_t>(address ^ 0x5A));
    }
    CHECK(!nrom->cpu_read(0x5FFF).has_value());
    CHECK(nrom->cpu_read(0x8000) == rom_first);
    return true;
}

TEST(chr_rom_reads_and_ignores_writes) {
    auto nrom = Nrom::create(cartridge(16384, false));

    CHECK(nrom != nullptr);
    CHECK(nrom->ppu_read(0x0000) == chr_byte(0));
    CHECK(nrom->ppu_read(0x0FFF) == chr_byte(0x0FFF));
    CHECK(nrom->ppu_read(0x1000) == chr_byte(0x1000));
    CHECK(nrom->ppu_read(0x1FFF) == chr_byte(0x1FFF));
    nrom->ppu_write(0x0123, static_cast<std::uint8_t>(chr_byte(0x0123) ^ 0xFF));
    CHECK(nrom->ppu_read(0x0123) == chr_byte(0x0123));
    return true;
}

TEST(chr_ram_is_written_and_read_back) {
    auto nrom = Nrom::create(cartridge(16384, true));

    CHECK(nrom != nullptr);
    CHECK(nrom->ppu_read(0x0000) == 0);
    CHECK(nrom->ppu_read(0x1FFF) == 0);
    nrom->ppu_write(0x0000, 0x11);
    nrom->ppu_write(0x1234, 0x22);
    nrom->ppu_write(0x1FFF, 0x33);
    CHECK(nrom->ppu_read(0x0000) == 0x11);
    CHECK(nrom->ppu_read(0x1234) == 0x22);
    CHECK(nrom->ppu_read(0x1FFF) == 0x33);
    CHECK(nrom->ppu_read(0x1233) == 0);
    /* RAM is per board: a second one starts empty. */
    auto other = Nrom::create(cartridge(16384, true));

    CHECK(other != nullptr && other->ppu_read(0x1234) == 0);
    return true;
}

TEST(mirroring_is_the_headers) {
    Cartridge cart = cartridge(16384, false);
    auto vertical = Nrom::create(cart);

    cart.mirroring = Mirroring::horizontal;
    auto horizontal = Nrom::create(cart);
    CHECK(vertical != nullptr && vertical->mirroring() == Mirroring::vertical);
    CHECK(horizontal != nullptr && horizontal->mirroring() == Mirroring::horizontal);
    return true;
}

TEST(unsupported_boards_are_refused) {
    Cartridge cart = cartridge(16384, false);

    cart.mapper = 1;
    CHECK(Nrom::create(cart) == nullptr);
    CHECK(Nrom::create(cartridge(8192, false)) == nullptr);
    cart = cartridge(16384, false);
    cart.chr.resize(16384);
    CHECK(Nrom::create(cart) == nullptr);
    CHECK(Nrom::create(cartridge(16384, false)) != nullptr);
    return true;
}

/* The table is the one list of boards: the window and the tools say its names and numbers. */
TEST(the_board_table_names_every_board_and_only_those) {
    const char* const names[] = {"NROM",  "MMC1",         "UxROM",         "CNROM", "MMC3",
                                 "AxROM", "GxROM", "Waixing MMC3", "Xianfeng MMC3"};
    const unsigned numbers[] = {0, 1, 2, 3, 4, 7, 66, 74, 191};
    unsigned named = 0;

    for (unsigned mapper = 0; mapper < 256; ++mapper) {
        named += qnes::board_name(mapper) != nullptr ? 1U : 0U;
    }
    CHECK(named == 9);
    for (unsigned i = 0; i < 9; ++i) {
        CHECK(std::string(qnes::board_name(numbers[i])) == names[i]);
    }
    CHECK(qnes::board_name(5) == nullptr && qnes::board_name(255) == nullptr);
    CHECK(qnes::supported_mappers() == "0, 1, 2, 3, 4, 7, 66, 74 and 191");
    return true;
}

/*
 * Every board in the table over a spread of exact byte sizes, including ones no iNES 1.0 header makes (a CHR
 * under one bank, a PRG that is not a power of two). A board that `create` accepts must keep every
 * access inside its ROM and RAM whatever the registers hold, so this writes random values to the
 * register addresses and reads and writes across both buses. It is the sanitizer build (README)
 * that turns a stray index into a failure.
 */
TEST(an_accepted_image_of_any_size_stays_in_bounds_for_any_register_values) {
    const std::size_t prg_sizes[] = {8192,   16384,  24576,  32768,  40000,  49152, 65536,
                                     98304,  131072, 262144, 393216, 524288, 1048576};
    const std::size_t chr_sizes[] = {0,    512,  1024, 2048,  4096,   6144,
                                     8192, 12288, 16384, 131072, 262144};
    std::mt19937 rng(1234);
    unsigned accepted = 0;

    for (std::uint16_t mapper = 0; mapper < 4096; ++mapper) {
        if (qnes::board_name(mapper) == nullptr) {
            continue;  // every board in the table is swept, so a new one is covered by being listed
        }
        for (const std::size_t prg_size : prg_sizes) {
            for (const std::size_t chr_size : chr_sizes) {
                Cartridge cart;

                cart.mapper = mapper;
                cart.prg.assign(prg_size, 0x5A);
                cart.chr.assign(chr_size, 0xA5);
                cart.chr_ram = chr_size == 0;
                const auto board = qnes::make_mapper(std::move(cart));

                if (!board) {
                    continue;
                }
                ++accepted;
                for (unsigned round = 0; round < 24; ++round) {
                    for (unsigned write = 0; write < 8; ++write) {
                        board->cpu_write(static_cast<std::uint16_t>(0x6000 + rng() % 0xA000),
                                         static_cast<std::uint8_t>(rng()));
                        board->cpu_cycle();
                        board->cpu_cycle();
                    }
                    for (std::uint32_t address = 0x4020; address < 0x10000; address += 97) {
                        (void)board->cpu_read(static_cast<std::uint16_t>(address));
                    }
                    for (std::uint32_t address = 0; address < 0x2000; address += 29) {
                        board->ppu_write(static_cast<std::uint16_t>(address),
                                         static_cast<std::uint8_t>(rng()));
                        (void)board->ppu_read(static_cast<std::uint16_t>(address));
                        board->ppu_address(static_cast<std::uint16_t>(address), round * 8192U + address);
                    }
                    (void)board->cpu_read(0xFFFC);  // the vectors, at the very end of the ROM
                    (void)board->cpu_read(0xFFFF);
                    (void)board->ppu_read(0x1FFF);
                }
            }
        }
    }
    CHECK(accepted > 100);  // the sweep reached the boards, not only the refusals
    return true;
}

}  // namespace
