#ifndef QNES_H
#define QNES_H

#include <m6502.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The version of the library, such as "0.1.0". */
const char* version(void);

/*
 * Initializes cpu as the NES's Ricoh 2A03: an NMOS 6502 whose ADC and SBC ignore decimal mode. The
 * bus is the console's memory map; the CPU makes one access per tick through its callbacks.
 */
m6502_error_t cpu_init(m6502_t* cpu, const m6502_bus_t* bus);

#ifdef __cplusplus
}
#endif

#endif
