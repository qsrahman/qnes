/* The header layout is the one on https://www.nesdev.org/wiki/INES. */
#include <qnes_ines.h>

#define HEADER_SIZE 16U
#define TRAINER_SIZE 512U
#define PRG_UNIT 16384U
#define CHR_UNIT 8192U

#define FLAGS6_VERTICAL 0x01
#define FLAGS6_BATTERY 0x02
#define FLAGS6_TRAINER 0x04
#define FLAGS6_FOUR_SCREEN 0x08
#define FLAGS7_FORMAT_MASK 0x0C
#define FLAGS7_NES2 0x08

qnes_ines_error_t qnes_ines_parse(const uint8_t* data, size_t size, qnes_cartridge_t* out) {
    qnes_cartridge_t cart = {0};
    size_t offset = HEADER_SIZE;
    uint8_t mapper_high;

    if (data == NULL || out == NULL) {
        return QNES_INES_ERROR_ARGUMENT;
    }
    if (size < HEADER_SIZE) {
        return QNES_INES_ERROR_TOO_SHORT;
    }
    if (data[0] != 'N' || data[1] != 'E' || data[2] != 'S' || data[3] != 0x1A) {
        return QNES_INES_ERROR_MAGIC;
    }
    if ((data[7] & FLAGS7_FORMAT_MASK) == FLAGS7_NES2) {
        return QNES_INES_ERROR_NES2;
    }
    if (data[4] == 0) {
        return QNES_INES_ERROR_NO_PRG;
    }

    cart.prg_size = (size_t)data[4] * PRG_UNIT;
    cart.chr_size = (size_t)data[5] * CHR_UNIT;
    cart.chr_ram = data[5] == 0;
    if (size - offset < (data[6] & FLAGS6_TRAINER ? TRAINER_SIZE : 0U)) {
        return QNES_INES_ERROR_TRUNCATED;
    }
    if (data[6] & FLAGS6_TRAINER) {
        cart.trainer = &data[offset];
        offset += TRAINER_SIZE;
    }
    if (size - offset < cart.prg_size || size - offset - cart.prg_size < cart.chr_size) {
        return QNES_INES_ERROR_TRUNCATED;
    }
    cart.prg = &data[offset];
    if (!cart.chr_ram) {
        cart.chr = &data[offset + cart.prg_size];
    }

    /* Old tools wrote text such as "DiskDude!" over bytes 7 to 15, which would corrupt the upper
     * mapper nibble, so it counts only when bytes 12 to 15 are clean. */
    mapper_high = (data[12] | data[13] | data[14] | data[15]) == 0 ? (uint8_t)(data[7] & 0xF0) : 0;
    cart.mapper = (uint8_t)((data[6] >> 4) | mapper_high);
    cart.battery = (data[6] & FLAGS6_BATTERY) != 0;
    if (data[6] & FLAGS6_FOUR_SCREEN) {
        cart.mirroring = QNES_MIRRORING_FOUR_SCREEN;
    } else {
        cart.mirroring = (data[6] & FLAGS6_VERTICAL) ? QNES_MIRRORING_VERTICAL
                                                      : QNES_MIRRORING_HORIZONTAL;
    }
    *out = cart;
    return QNES_INES_OK;
}
