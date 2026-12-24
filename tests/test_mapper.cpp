/* NROM, driven only through the Mapper interface. */
#include <mapper.h>
#include <nrom.h>

#include <array>
#include <cstdint>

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

}  // namespace
