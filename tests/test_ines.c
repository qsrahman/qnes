/* The iNES loader, on headers built by hand: no ROM file is needed. */
#include <stdint.h>
#include <string.h>

#include <qnes_ines.h>

#include "test_common.h"

#define HEADER 16U
#define TRAINER 512U
#define PRG_UNIT 16384U
#define CHR_UNIT 8192U

typedef struct {
    uint8_t prg_units;
    uint8_t chr_units;
    uint8_t flags6;
    uint8_t flags7;
    uint8_t tail[4];  // bytes 12 to 15
    size_t extra;     // bytes after the CHR ROM
} image_spec_t;

/*
 * Builds a file in image: the header, the trainer if flags6 says so, then PRG and CHR filled with
 * 0x10 + n and 0x20 + n so that a pointer into the wrong part is noticed. Returns the file's size.
 */
static size_t build(uint8_t* image, size_t capacity, const image_spec_t* spec) {
    size_t size = HEADER;
    size_t i;
    const size_t trainer = (spec->flags6 & 0x04) ? TRAINER : 0;
    const size_t prg = (size_t)spec->prg_units * PRG_UNIT;
    const size_t chr = (size_t)spec->chr_units * CHR_UNIT;

    memset(image, 0, capacity);
    memcpy(image, "NES\x1A", 4);
    image[4] = spec->prg_units;
    image[5] = spec->chr_units;
    image[6] = spec->flags6;
    image[7] = spec->flags7;
    memcpy(&image[12], spec->tail, 4);
    for (i = 0; i < trainer; ++i) {
        image[size + i] = 0xAA;
    }
    size += trainer;
    for (i = 0; i < prg; ++i) {
        image[size + i] = (uint8_t)(0x10 + (i & 0x0F));
    }
    size += prg;
    for (i = 0; i < chr; ++i) {
        image[size + i] = (uint8_t)(0x20 + (i & 0x0F));
    }
    return size + chr + spec->extra;
}

static uint8_t image[HEADER + TRAINER + 2 * PRG_UNIT + CHR_UNIT + 64];

static int test_a_plain_image_is_located(void) {
    const image_spec_t spec = {.prg_units = 2, .chr_units = 1, .flags6 = 0x01};
    qnes_cartridge_t cart;
    const size_t size = build(image, sizeof image, &spec);

    CHECK(qnes_ines_parse(image, size, &cart) == QNES_INES_OK);
    CHECK(cart.mapper == 0 && cart.mirroring == QNES_MIRRORING_VERTICAL);
    CHECK(!cart.battery && !cart.chr_ram && cart.trainer == NULL);
    CHECK(cart.prg == &image[HEADER] && cart.prg_size == 2 * PRG_UNIT);
    CHECK(cart.chr == &image[HEADER + 2 * PRG_UNIT] && cart.chr_size == CHR_UNIT);
    CHECK(cart.prg[0] == 0x10 && cart.chr[0] == 0x20);
    return 1;
}

static int test_no_chr_rom_means_chr_ram(void) {
    const image_spec_t spec = {.prg_units = 1};
    qnes_cartridge_t cart;
    const size_t size = build(image, sizeof image, &spec);

    CHECK(qnes_ines_parse(image, size, &cart) == QNES_INES_OK);
    CHECK(cart.chr_ram && cart.chr == NULL && cart.chr_size == 0);
    CHECK(cart.prg_size == PRG_UNIT && cart.mirroring == QNES_MIRRORING_HORIZONTAL);
    return 1;
}

static int test_battery_trainer_and_four_screen_flags(void) {
    image_spec_t spec = {.prg_units = 1, .chr_units = 1, .flags6 = 0x02 | 0x04};
    qnes_cartridge_t cart;
    size_t size = build(image, sizeof image, &spec);

    CHECK(qnes_ines_parse(image, size, &cart) == QNES_INES_OK);
    CHECK(cart.battery && cart.trainer == &image[HEADER]);
    CHECK(cart.trainer[0] == 0xAA && cart.trainer[TRAINER - 1] == 0xAA);
    CHECK(cart.prg == &image[HEADER + TRAINER] && cart.prg[0] == 0x10);

    /* Four-screen wins over the vertical bit, whichever way it is set. */
    for (spec.flags6 = 0x08; spec.flags6 <= 0x09; ++spec.flags6) {
        size = build(image, sizeof image, &spec);
        CHECK(qnes_ines_parse(image, size, &cart) == QNES_INES_OK);
        CHECK(cart.mirroring == QNES_MIRRORING_FOUR_SCREEN);
    }
    return 1;
}

static int test_the_mapper_comes_from_both_flag_bytes(void) {
    image_spec_t spec = {.prg_units = 1, .flags6 = 0x10, .flags7 = 0x40};
    qnes_cartridge_t cart;
    size_t size = build(image, sizeof image, &spec);

    CHECK(qnes_ines_parse(image, size, &cart) == QNES_INES_OK);
    CHECK(cart.mapper == 0x41);

    /* "DiskDude!" in bytes 7 to 15 once made the upper nibble 4 on a mapper-1 game; the clean
     * bytes 12 to 15 are what say whether the nibble can be believed. */
    memcpy(spec.tail, "ude!", 4);
    size = build(image, sizeof image, &spec);
    CHECK(qnes_ines_parse(image, size, &cart) == QNES_INES_OK);
    CHECK(cart.mapper == 0x01);
    return 1;
}

static int test_extra_bytes_after_the_chr_rom_are_ignored(void) {
    const image_spec_t spec = {.prg_units = 1, .chr_units = 1, .extra = 64};
    qnes_cartridge_t cart;
    const size_t size = build(image, sizeof image, &spec);

    CHECK(qnes_ines_parse(image, size, &cart) == QNES_INES_OK);
    CHECK(cart.chr_size == CHR_UNIT);
    return 1;
}

/* The expected error is returned and out is left exactly as it was. */
static int rejects(const uint8_t* data, size_t size, qnes_ines_error_t error) {
    qnes_cartridge_t cart;
    qnes_cartridge_t before;

    memset(&cart, 0x5A, sizeof cart);
    before = cart;
    return qnes_ines_parse(data, size, &cart) == error && memcmp(&cart, &before, sizeof cart) == 0;
}

static int test_bad_images_are_rejected(void) {
    image_spec_t spec = {.prg_units = 2, .chr_units = 1};
    qnes_cartridge_t cart;
    const size_t size = build(image, sizeof image, &spec);

    CHECK(qnes_ines_parse(NULL, size, &cart) == QNES_INES_ERROR_ARGUMENT);
    CHECK(qnes_ines_parse(image, size, NULL) == QNES_INES_ERROR_ARGUMENT);
    CHECK(rejects(image, 0, QNES_INES_ERROR_TOO_SHORT));
    CHECK(rejects(image, HEADER - 1, QNES_INES_ERROR_TOO_SHORT));

    image[3] = 0x1B;
    CHECK(rejects(image, size, QNES_INES_ERROR_MAGIC));
    image[3] = 0x1A;
    image[0] = 'M';
    CHECK(rejects(image, size, QNES_INES_ERROR_MAGIC));
    image[0] = 'N';

    image[7] = 0x08;
    CHECK(rejects(image, size, QNES_INES_ERROR_NES2));
    image[7] = 0;

    image[4] = 0;
    CHECK(rejects(image, size, QNES_INES_ERROR_NO_PRG));
    image[4] = 2;
    CHECK(qnes_ines_parse(image, size, &cart) == QNES_INES_OK);
    return 1;
}

static int test_truncated_images_are_rejected(void) {
    image_spec_t spec = {.prg_units = 2, .chr_units = 1};
    size_t size = build(image, sizeof image, &spec);

    /* One byte short of the CHR ROM, then of the PRG ROM, then the file of just a header. */
    CHECK(rejects(image, size - 1, QNES_INES_ERROR_TRUNCATED));
    CHECK(rejects(image, HEADER + 2 * PRG_UNIT - 1, QNES_INES_ERROR_TRUNCATED));
    CHECK(rejects(image, HEADER, QNES_INES_ERROR_TRUNCATED));

    /* The trainer counts too: a file that fits without it does not fit with it. */
    spec.flags6 = 0x04;
    size = build(image, sizeof image, &spec);
    CHECK(rejects(image, size - TRAINER, QNES_INES_ERROR_TRUNCATED));
    CHECK(rejects(image, HEADER + TRAINER - 1, QNES_INES_ERROR_TRUNCATED));
    return 1;
}

int test_ines_loader(void) {
    return test_a_plain_image_is_located() && test_no_chr_rom_means_chr_ram() &&
           test_battery_trainer_and_four_screen_flags() &&
           test_the_mapper_comes_from_both_flag_bytes() &&
           test_extra_bytes_after_the_chr_rom_are_ignored() && test_bad_images_are_rejected() &&
           test_truncated_images_are_rejected();
}
