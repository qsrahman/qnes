/* Mapper 0: https://www.nesdev.org/wiki/NROM */
#include <qnes_mapper.h>

#define PRG_START 0x8000U
#define PRG_16K 16384U
#define PRG_32K 32768U
#define CHR_SIZE 8192U

static bool nrom_cpu_read(qnes_mapper_t* mapper, uint16_t address, uint8_t* value) {
    const qnes_nrom_t* nrom = (const qnes_nrom_t*)mapper;

    if (address < PRG_START) {
        return false;
    }
    /* The ROM size is a power of two, so a 16 KB ROM repeats by masking. */
    *value = nrom->prg[(address - PRG_START) & (nrom->prg_size - 1)];
    return true;
}

static void nrom_cpu_write(qnes_mapper_t* mapper, uint16_t address, uint8_t value) {
    /* There are no registers and the PRG is ROM. */
    (void)mapper;
    (void)address;
    (void)value;
}

static uint8_t nrom_ppu_read(qnes_mapper_t* mapper, uint16_t address) {
    const qnes_nrom_t* nrom = (const qnes_nrom_t*)mapper;

    return nrom->chr_rom != NULL ? nrom->chr_rom[address & (CHR_SIZE - 1)]
                                 : nrom->chr_ram[address & (CHR_SIZE - 1)];
}

static void nrom_ppu_write(qnes_mapper_t* mapper, uint16_t address, uint8_t value) {
    qnes_nrom_t* nrom = (qnes_nrom_t*)mapper;

    if (nrom->chr_rom == NULL) {
        nrom->chr_ram[address & (CHR_SIZE - 1)] = value;
    }
}

static qnes_mirroring_t nrom_mirroring(const qnes_mapper_t* mapper) {
    return ((const qnes_nrom_t*)mapper)->mirroring;
}

static const qnes_mapper_ops_t nrom_ops = {
    nrom_cpu_read, nrom_cpu_write, nrom_ppu_read, nrom_ppu_write, nrom_mirroring,
};

qnes_mapper_error_t qnes_nrom_init(qnes_nrom_t* nrom, const qnes_cartridge_t* cart) {
    if (nrom == NULL || cart == NULL) {
        return QNES_MAPPER_ERROR_ARGUMENT;
    }
    if (cart->mapper != 0 || (cart->prg_size != PRG_16K && cart->prg_size != PRG_32K) ||
        (!cart->chr_ram && cart->chr_size != CHR_SIZE)) {
        return QNES_MAPPER_ERROR_UNSUPPORTED;
    }
    *nrom = (qnes_nrom_t){
        .base = {&nrom_ops},
        .prg = cart->prg,
        .prg_size = cart->prg_size,
        .chr_rom = cart->chr_ram ? NULL : cart->chr,
        .mirroring = cart->mirroring,
    };
    return QNES_MAPPER_OK;
}
