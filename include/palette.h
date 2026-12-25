#ifndef QNES_PALETTE_H
#define QNES_PALETTE_H

#include <cstdint>

namespace qnes {

/*
 * The NTSC 2C02's colors as RGB. An entry is the PPU's color number (0-63) with the emphasis bits
 * of $2001 (bits 7-5: blue, green, red) above it as bits 8-6, so 512 entries. The value is
 * 0x00RRGGBB.
 *
 * The wiki gives no RGB table for the 2C02, only the composite signal's voltages and a decoder, so
 * the table is made from those (https://www.nesdev.org/wiki/NTSC_video): a pixel's 12 samples of
 * the signal are summed into Y, U and V and converted to RGB. A color is a luma (bits 5-4), a hue
 * (bits 3-0) and the emphasis. Others' palettes differ in black level, saturation and hue; this is
 * one profile (see PLAN.md). The table is the NTSC one for every region: the 2C07's colors are
 * not generated here (PLAN.md, step 10.5); the PPU only reorders the emphasis bits on PAL.
 */
std::uint32_t rgb(unsigned entry);

}  // namespace qnes

#endif
