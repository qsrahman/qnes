#ifndef MAPPER_H
#define MAPPER_H

#include <ines.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mapper mapper_t;

/*
 * What a cartridge board does, as the console sees it. The CPU side is the cartridge's part of the
 * CPU bus ($4020 to $FFFF); the PPU side is the pattern tables ($0000 to $1FFF). A mapper is the
 * first member of its own struct, which holds its state.
 */
typedef struct {
    /* Returns false when the board puts nothing on the bus at address: an open-bus read. */
    bool (*cpu_read)(mapper_t* mapper, uint16_t address, uint8_t* value);
    void (*cpu_write)(mapper_t* mapper, uint16_t address, uint8_t value);
    uint8_t (*ppu_read)(mapper_t* mapper, uint16_t address);
    void (*ppu_write)(mapper_t* mapper, uint16_t address, uint8_t value);
    /* The nametable arrangement now: fixed on some boards, set by registers on others. */
    mirroring_t (*mirroring)(const mapper_t* mapper);
} mapper_ops_t;

struct mapper {
    const mapper_ops_t* ops;
};

bool mapper_cpu_read(mapper_t* mapper, uint16_t address, uint8_t* value);
void mapper_cpu_write(mapper_t* mapper, uint16_t address, uint8_t value);
uint8_t mapper_ppu_read(mapper_t* mapper, uint16_t address);
void mapper_ppu_write(mapper_t* mapper, uint16_t address, uint8_t value);
mirroring_t mapper_mirroring(const mapper_t* mapper);

typedef enum {
    MAPPER_OK,
    MAPPER_ERROR_ARGUMENT,    // A required pointer is null.
    MAPPER_ERROR_UNSUPPORTED  // Not this mapper, or a size this board never had.
} mapper_error_t;

/*
 * Mapper 0. PRG ROM is 16 KB, repeated through $8000 to $FFFF, or 32 KB. CHR is 8 KB of ROM or, when
 * the image has none, of RAM; the nametable arrangement is the header's. There is no PRG RAM.
 */
typedef struct {
    mapper_t base;
    const uint8_t* prg;
    size_t prg_size;
    const uint8_t* chr_rom;  // null when the board has CHR RAM
    uint8_t chr_ram[8192];
    mirroring_t mirroring;
} nrom_t;

/* The cartridge's bytes must outlive nrom. */
mapper_error_t nrom_init(nrom_t* nrom, const cartridge_t* cart);

#ifdef __cplusplus
}
#endif

#endif
