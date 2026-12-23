/* NROM, driven only through the mapper interface. */
#include <stdint.h>
#include <string.h>

#include <qnes_mapper.h>

#include "test_common.h"

static uint8_t prg[32768];
static uint8_t chr[8192];

/*
 * 251 is prime and does not divide 16384, so a PRG byte and the one 16 KB further on always differ,
 * and a wrong mirror shows.
 */
static void fill(void) {
    size_t i;

    for (i = 0; i < sizeof prg; ++i) {
        prg[i] = (uint8_t)(i % 251);
    }
    for (i = 0; i < sizeof chr; ++i) {
        chr[i] = (uint8_t)(0x80 + i % 127);
    }
}

static qnes_cartridge_t cartridge(size_t prg_size, bool chr_ram) {
    qnes_cartridge_t cart = {0};

    cart.prg = prg;
    cart.prg_size = prg_size;
    cart.chr_ram = chr_ram;
    cart.chr = chr_ram ? NULL : chr;
    cart.chr_size = chr_ram ? 0 : sizeof chr;
    cart.mirroring = QNES_MIRRORING_VERTICAL;
    return cart;
}

static int test_32k_prg_is_mapped_straight(void) {
    const qnes_cartridge_t cart = cartridge(32768, false);
    qnes_nrom_t nrom;
    uint8_t value;

    fill();
    CHECK(prg[0] != prg[0x4000]);
    CHECK(qnes_nrom_init(&nrom, &cart) == QNES_MAPPER_OK);
    CHECK(qnes_mapper_cpu_read(&nrom.base, 0x8000, &value) && value == prg[0]);
    CHECK(qnes_mapper_cpu_read(&nrom.base, 0xBFFF, &value) && value == prg[0x3FFF]);
    CHECK(qnes_mapper_cpu_read(&nrom.base, 0xC000, &value) && value == prg[0x4000]);
    CHECK(qnes_mapper_cpu_read(&nrom.base, 0xFFFF, &value) && value == prg[0x7FFF]);
    return 1;
}

static int test_16k_prg_repeats_in_the_upper_half(void) {
    const qnes_cartridge_t cart = cartridge(16384, false);
    qnes_nrom_t nrom;
    uint8_t low;
    uint8_t high;
    uint16_t offset;

    fill();
    CHECK(qnes_nrom_init(&nrom, &cart) == QNES_MAPPER_OK);
    for (offset = 0; offset < 0x4000; offset = (uint16_t)(offset + 0x3FD)) {
        CHECK(qnes_mapper_cpu_read(&nrom.base, (uint16_t)(0x8000 + offset), &low));
        CHECK(qnes_mapper_cpu_read(&nrom.base, (uint16_t)(0xC000 + offset), &high));
        CHECK(low == prg[offset] && high == prg[offset]);
    }
    /* The vectors at the end of the address space are the last bytes of the one bank. */
    CHECK(qnes_mapper_cpu_read(&nrom.base, 0xFFFC, &low) && low == prg[0x3FFC]);
    CHECK(qnes_mapper_cpu_read(&nrom.base, 0xFFFF, &high) && high == prg[0x3FFF]);
    return 1;
}

static int test_below_the_prg_the_board_drives_nothing(void) {
    const qnes_cartridge_t cart = cartridge(32768, false);
    qnes_nrom_t nrom;
    const uint16_t addresses[] = {0x4020, 0x5FFF, 0x6000, 0x7FFF};
    uint8_t value = 0x5A;
    size_t i;

    fill();
    CHECK(qnes_nrom_init(&nrom, &cart) == QNES_MAPPER_OK);
    for (i = 0; i < sizeof addresses / sizeof addresses[0]; ++i) {
        CHECK(!qnes_mapper_cpu_read(&nrom.base, addresses[i], &value));
        CHECK(value == 0x5A);
    }
    return 1;
}

static int test_writes_to_the_prg_rom_change_nothing(void) {
    const qnes_cartridge_t cart = cartridge(32768, false);
    qnes_nrom_t nrom;
    const uint16_t addresses[] = {0x8000, 0xBFFF, 0xFFFF};
    size_t i;

    fill();
    CHECK(qnes_nrom_init(&nrom, &cart) == QNES_MAPPER_OK);
    for (i = 0; i < sizeof addresses / sizeof addresses[0]; ++i) {
        uint8_t before;
        uint8_t after;

        CHECK(qnes_mapper_cpu_read(&nrom.base, addresses[i], &before));
        qnes_mapper_cpu_write(&nrom.base, addresses[i], (uint8_t)(before ^ 0xFF));
        CHECK(qnes_mapper_cpu_read(&nrom.base, addresses[i], &after) && after == before);
    }
    /* A write below the PRG does not make the board start answering there either. */
    qnes_mapper_cpu_write(&nrom.base, 0x6000, 0x42);
    {
        uint8_t value = 0x5A;

        CHECK(!qnes_mapper_cpu_read(&nrom.base, 0x6000, &value) && value == 0x5A);
    }
    return 1;
}

static int test_chr_rom_reads_and_ignores_writes(void) {
    const qnes_cartridge_t cart = cartridge(16384, false);
    qnes_nrom_t nrom;

    fill();
    CHECK(qnes_nrom_init(&nrom, &cart) == QNES_MAPPER_OK);
    CHECK(qnes_mapper_ppu_read(&nrom.base, 0x0000) == chr[0]);
    CHECK(qnes_mapper_ppu_read(&nrom.base, 0x0FFF) == chr[0x0FFF]);
    CHECK(qnes_mapper_ppu_read(&nrom.base, 0x1000) == chr[0x1000]);
    CHECK(qnes_mapper_ppu_read(&nrom.base, 0x1FFF) == chr[0x1FFF]);
    qnes_mapper_ppu_write(&nrom.base, 0x0123, (uint8_t)(chr[0x0123] ^ 0xFF));
    CHECK(qnes_mapper_ppu_read(&nrom.base, 0x0123) == chr[0x0123]);
    return 1;
}

static int test_chr_ram_is_written_and_read_back(void) {
    const qnes_cartridge_t cart = cartridge(16384, true);
    qnes_nrom_t nrom;

    fill();
    CHECK(qnes_nrom_init(&nrom, &cart) == QNES_MAPPER_OK);
    CHECK(qnes_mapper_ppu_read(&nrom.base, 0x0000) == 0);
    CHECK(qnes_mapper_ppu_read(&nrom.base, 0x1FFF) == 0);
    qnes_mapper_ppu_write(&nrom.base, 0x0000, 0x11);
    qnes_mapper_ppu_write(&nrom.base, 0x1234, 0x22);
    qnes_mapper_ppu_write(&nrom.base, 0x1FFF, 0x33);
    CHECK(qnes_mapper_ppu_read(&nrom.base, 0x0000) == 0x11);
    CHECK(qnes_mapper_ppu_read(&nrom.base, 0x1234) == 0x22);
    CHECK(qnes_mapper_ppu_read(&nrom.base, 0x1FFF) == 0x33);
    CHECK(qnes_mapper_ppu_read(&nrom.base, 0x1233) == 0);
    /* RAM is per board: a second one starts empty. */
    {
        qnes_nrom_t other;

        CHECK(qnes_nrom_init(&other, &cart) == QNES_MAPPER_OK);
        CHECK(qnes_mapper_ppu_read(&other.base, 0x1234) == 0);
    }
    return 1;
}

static int test_mirroring_is_the_headers(void) {
    qnes_cartridge_t cart = cartridge(16384, false);
    qnes_nrom_t nrom;

    fill();
    CHECK(qnes_nrom_init(&nrom, &cart) == QNES_MAPPER_OK);
    CHECK(qnes_mapper_mirroring(&nrom.base) == QNES_MIRRORING_VERTICAL);
    cart.mirroring = QNES_MIRRORING_HORIZONTAL;
    CHECK(qnes_nrom_init(&nrom, &cart) == QNES_MAPPER_OK);
    CHECK(qnes_mapper_mirroring(&nrom.base) == QNES_MIRRORING_HORIZONTAL);
    return 1;
}

static int test_unsupported_boards_are_refused(void) {
    qnes_cartridge_t cart = cartridge(16384, false);
    qnes_nrom_t nrom;

    fill();
    CHECK(qnes_nrom_init(NULL, &cart) == QNES_MAPPER_ERROR_ARGUMENT);
    CHECK(qnes_nrom_init(&nrom, NULL) == QNES_MAPPER_ERROR_ARGUMENT);
    cart.mapper = 1;
    CHECK(qnes_nrom_init(&nrom, &cart) == QNES_MAPPER_ERROR_UNSUPPORTED);
    cart = cartridge(8192, false);
    CHECK(qnes_nrom_init(&nrom, &cart) == QNES_MAPPER_ERROR_UNSUPPORTED);
    cart = cartridge(16384, false);
    cart.chr_size = 16384;
    CHECK(qnes_nrom_init(&nrom, &cart) == QNES_MAPPER_ERROR_UNSUPPORTED);
    cart = cartridge(16384, false);
    CHECK(qnes_nrom_init(&nrom, &cart) == QNES_MAPPER_OK);
    return 1;
}

int test_nrom(void) {
    return test_32k_prg_is_mapped_straight() && test_16k_prg_repeats_in_the_upper_half() &&
           test_below_the_prg_the_board_drives_nothing() &&
           test_writes_to_the_prg_rom_change_nothing() && test_chr_rom_reads_and_ignores_writes() &&
           test_chr_ram_is_written_and_read_back() && test_mirroring_is_the_headers() &&
           test_unsupported_boards_are_refused();
}
