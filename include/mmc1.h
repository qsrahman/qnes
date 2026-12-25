#ifndef MMC1_H
#define MMC1_H

#include <board.h>

namespace qnes {

/*
 * Mapper 1, https://www.nesdev.org/wiki/MMC1. Four 5-bit registers are loaded one bit at a time:
 * each write to $8000-$FFFF with bit 7 clear shifts its bit 0 in (low bit first), and the fifth
 * one stores the five bits in the register that address bits 14-13 name (0 control, 1 CHR bank 0,
 * 2 CHR bank 1, 3 PRG bank). A write with bit 7 set empties the shift register and sets the
 * control's PRG mode to 3. A write on the cycle after another write is ignored (a read-modify-write
 * instruction does that; its second write is the one the chip drops), except for the bit 7 reset;
 * the board learns the cycle from cpu_cycle.
 *
 * Control: bits 0-1 mirroring (single screen low or high, vertical, horizontal); bits 2-3 PRG
 * mode (0 and 1: one 32 KB bank; 2: first 16 KB bank fixed at $8000, the register's at $C000; 3:
 * last bank fixed at $C000, the register's at $8000); bit 4 CHR mode (0: one 8 KB bank, 1: two 4 KB
 * banks).
 *
 * Choices the wiki leaves open: power-on is the shift register empty and control $0C (mode 3, the
 * state it "seems to reliably" start in; the mirroring bits are not given), bank numbers past
 * the ROM wrap, PRG RAM is 8 KB, always on and not banked (bit 4 of the PRG register, the disable
 * of the MMC1B, is ignored: it only protects the RAM), and a 512 KB PRG ROM is split in two 256 KB
 * halves, the CHR bank 0 register's bit 4 choosing which (SUROM).
 */
class Mmc1 final : public BoardOf<Mmc1> {
public:
    void cpu_cycle() override { ++cycle_; }

private:
    friend class BoardOf<Mmc1>;

    static bool accepts(const Cartridge& cart);
    explicit Mmc1(Cartridge cart) : BoardOf(std::move(cart)) { use_prg_ram(true); }
    void update_banks() override;
    void write_register(std::uint16_t address, std::uint8_t value) override;
    void board_state(StateIo& io) override;

    void load_register(std::uint16_t address, std::uint8_t value);

    static constexpr std::uint8_t empty_shift = 0x10;

    std::uint8_t shift_ = empty_shift;  // a 1 above the bits so far: it reaches bit 0 when full
    std::uint8_t control_ = 0x0C;
    std::uint8_t chr0_ = 0;
    std::uint8_t chr1_ = 0;
    std::uint8_t prg_ = 0;
    std::uint64_t cycle_ = 0;  // CPU cycles run, as cpu_cycle counts them
    std::uint64_t last_write_ = ~std::uint64_t{0};  // cycle_ of the last write to $8000 up, + 1
};

}  // namespace qnes

#endif
