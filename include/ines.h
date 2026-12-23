#ifndef INES_H
#define INES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    INES_OK,
    INES_ERROR_ARGUMENT,     // A required pointer is null.
    INES_ERROR_TOO_SHORT,    // There is no whole 16-byte header.
    INES_ERROR_MAGIC,        // The header does not start with "NES" and $1A.
    INES_ERROR_NES2,         // An NES 2.0 header; not supported yet.
    INES_ERROR_NO_PRG,       // The header declares no PRG ROM.
    INES_ERROR_TRUNCATED     // The file is shorter than its header says.
} ines_error_t;

typedef enum {
    MIRRORING_HORIZONTAL,  // $2000 and $2400 are one table, $2800 and $2C00 the other.
    MIRRORING_VERTICAL,    // $2000 and $2800 are one table, $2400 and $2C00 the other.
    MIRRORING_FOUR_SCREEN  // The cartridge supplies all four tables.
} mirroring_t;

/*
 * What an iNES image holds. The pointers are views into the bytes given to ines_parse, which
 * must stay alive and unchanged as long as the cartridge is used; nothing is copied.
 */
typedef struct {
    uint8_t mapper;           // The iNES mapper number, 0 to 255.
    mirroring_t mirroring;  // From the header; a mapper that controls it overrides this.
    bool battery;             // Battery-backed PRG RAM at $6000 to $7FFF.
    bool chr_ram;             // No CHR ROM: the board has CHR RAM, and chr is null.
    const uint8_t* trainer;   // 512 bytes for $7000, or null.
    const uint8_t* prg;       // PRG ROM, a multiple of 16 KB.
    size_t prg_size;
    const uint8_t* chr;       // CHR ROM, a multiple of 8 KB, or null with chr_ram.
    size_t chr_size;
} cartridge_t;

/*
 * Reads the header of an iNES file in memory and locates its parts. On any error nothing is written
 * to out. Bytes after the CHR ROM, such as PlayChoice data, are ignored.
 */
ines_error_t ines_parse(const uint8_t* data, size_t size, cartridge_t* out);

#ifdef __cplusplus
}
#endif

#endif
