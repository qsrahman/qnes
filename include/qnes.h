#ifndef QNES_H
#define QNES_H

#include <m6502.h>

#include <string_view>

namespace qnes {

/* The version of the library, such as "0.11.0". */
std::string_view version();

/* The NES's CPU, a Ricoh 2A03: an NMOS 6502 whose ADC and SBC ignore decimal mode. */
m6502_config_t ricoh_2a03_config();

}  // namespace qnes

#endif
