#ifndef MMC1_H
#define MMC1_H

#include <mapper.h>

#include <array>
#include <memory>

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
class Mmc1 final : public Mapper {
public:
    /* Null when the image is not mapper 1, or has a PRG that is not 32 to 256 KB in 16 KB steps or
     * exactly 512 KB, or a CHR ROM that is not a multiple of 8 KB with CHR RAM declared. */
    static std::unique_ptr<Mmc1> create(Cartridge cart);

    std::optional<std::uint8_t> cpu_read(std::uint16_t address) override;
    void cpu_write(std::uint16_t address, std::uint8_t value) override;
    void cpu_cycle() override { ++cycle_; }
    /* The 8 KB of PRG RAM, when the header says it has a battery. */
    std::vector<std::uint8_t> save_ram() const override;
    bool load_ram(const std::vector<std::uint8_t>& bytes) override;
    std::uint8_t ppu_read(std::uint16_t address) override;
    void ppu_write(std::uint16_t address, std::uint8_t value) override;
    Mirroring mirroring() const override;

    void state(StateIo& io) override;

private:
    explicit Mmc1(Cartridge cart);

    void load_register(std::uint16_t address, std::uint8_t value);
    std::size_t prg_bank(std::uint16_t address) const;  // of 16 KB, for an address of $8000 up
    std::size_t chr_index(std::uint16_t address) const;

    Cartridge cart_;
    std::array<std::uint8_t, 8192> chr_ram_{};
    std::array<std::uint8_t, 8192> prg_ram_{};
    std::uint8_t shift_ = empty_shift;  // a 1 above the bits so far: it reaches bit 0 when full
    std::uint8_t control_ = 0x0C;
    std::uint8_t chr0_ = 0;
    std::uint8_t chr1_ = 0;
    std::uint8_t prg_ = 0;
    std::uint64_t cycle_ = 0;  // CPU cycles run, as cpu_cycle counts them
    std::uint64_t last_write_ = ~std::uint64_t{0};  // cycle_ of the last write to $8000 up, + 1
    static constexpr std::uint8_t empty_shift = 0x10;
};

}  // namespace qnes

#endif
