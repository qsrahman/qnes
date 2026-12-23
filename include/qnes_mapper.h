#ifndef QNES_MAPPER_H
#define QNES_MAPPER_H

#include <qnes_ines.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct qnes_mapper qnes_mapper_t;

/*
 * What a cartridge board does, as the console sees it. The CPU side is the cartridge's part of the
 * CPU bus ($4020 to $FFFF); the PPU side is the pattern tables ($0000 to $1FFF). A mapper is the
 * first member of its own struct, which holds its state.
 */
typedef struct {
    /* Returns false when the board puts nothing on the bus at address: an open-bus read. */
    bool (*cpu_read)(qnes_mapper_t* mapper, uint16_t address, uint8_t* value);
    void (*cpu_write)(qnes_mapper_t* mapper, uint16_t address, uint8_t value);
    uint8_t (*ppu_read)(qnes_mapper_t* mapper, uint16_t address);
    void (*ppu_write)(qnes_mapper_t* mapper, uint16_t address, uint8_t value);
    /* The nametable arrangement now: fixed on some boards, set by registers on others. */
    qnes_mirroring_t (*mirroring)(const qnes_mapper_t* mapper);
} qnes_mapper_ops_t;

struct qnes_mapper {
    const qnes_mapper_ops_t* ops;
};

bool qnes_mapper_cpu_read(qnes_mapper_t* mapper, uint16_t address, uint8_t* value);
void qnes_mapper_cpu_write(qnes_mapper_t* mapper, uint16_t address, uint8_t value);
uint8_t qnes_mapper_ppu_read(qnes_mapper_t* mapper, uint16_t address);
void qnes_mapper_ppu_write(qnes_mapper_t* mapper, uint16_t address, uint8_t value);
qnes_mirroring_t qnes_mapper_mirroring(const qnes_mapper_t* mapper);

typedef enum {
    QNES_MAPPER_OK,
    QNES_MAPPER_ERROR_ARGUMENT,    // A required pointer is null.
    QNES_MAPPER_ERROR_UNSUPPORTED  // Not this mapper, or a size this board never had.
} qnes_mapper_error_t;

/*
 * Mapper 0. PRG ROM is 16 KB, repeated through $8000 to $FFFF, or 32 KB. CHR is 8 KB of ROM or, when
 * the image has none, of RAM; the nametable arrangement is the header's. There is no PRG RAM.
 */
typedef struct {
    qnes_mapper_t base;
    const uint8_t* prg;
    size_t prg_size;
    const uint8_t* chr_rom;  // null when the board has CHR RAM
    uint8_t chr_ram[8192];
    qnes_mirroring_t mirroring;
} qnes_nrom_t;

/* The cartridge's bytes must outlive nrom. */
qnes_mapper_error_t qnes_nrom_init(qnes_nrom_t* nrom, const qnes_cartridge_t* cart);

#ifdef __cplusplus
}
#endif

#endif
