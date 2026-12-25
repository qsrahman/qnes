#ifndef CPU_H
#define CPU_H

#include <m6502.hpp>

namespace qnes {

/* The C++ face of the CPU library lives with the library; the console uses it under its own name. */
using mos65xx::Access;
using mos65xx::Cpu;
using mos65xx::Tick;

}  // namespace qnes

#endif
