#ifndef REGION_H
#define REGION_H

namespace qnes {

/*
 * The console's television standard, which the PPU, the APU and the console's clock ratio follow
 * (https://www.nesdev.org/wiki/Cycle_reference_chart). Every component built without one is NTSC.
 */
enum class Region { ntsc, pal };

}  // namespace qnes

#endif
