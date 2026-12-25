#ifndef MMC3_H
#define MMC3_H

#include <board.h>

#include <array>
#include <optional>

namespace qnes {

/*
 * Mapper 4, https://www.nesdev.org/wiki/MMC3. Registers come in even and odd pairs by address bit
 * 0 within each 8 KB of $8000-$FFFF:
 *   $8000 bank select: bits 0-2 name the bank register R0-R7 the next $8001 loads, bit 6 the PRG
 *         mode, bit 7 the CHR inversion.  $8001 bank data.
 *   $A000 mirroring (bit 0: 0 vertical, 1 horizontal; none with four-screen).  $A001 PRG RAM:
 *         bit 7 chip enable, bit 6 write protect.
 *   $C000 IRQ latch.  $C001 IRQ reload.  $E000 IRQ disable and acknowledge.  $E001 IRQ enable.
 * R0 and R1 are 2 KB CHR banks (the low bit is ignored), R2-R5 1 KB ones; R6 and R7 are 8 KB PRG
 * banks (six bits), the last two banks of the ROM filling the rest.
 *
 * The IRQ counter is clocked by a rising edge of PPU address line A12 that follows at least
 * a_high_after_low dots of A12 low, which is once a line when the background and the sprites use
 * different pattern tables. The board learns the PPU's addresses from ppu_address. A clock with
 * the counter at 0 loads the latch, else decrements; if that leaves 0 with IRQs enabled, the IRQ is
 * asserted until $E000 writes. That is the "new" behavior (Sharp MMC3B and C, NES 2.0 submapper 0,
 * and what an iNES 1.0 image gets), where a latch of 0 gives an IRQ every line. NES 2.0 submapper 4
 * (Sharp MMC3A and all NEC chips) gets the "old" one: the IRQ is raised only when the counter
 * changes to 0 from another value, by counting down or by reloading, so a latch of 0 gives one IRQ
 * (from the reload that $C001 forces) and no more. The wiki says both "transition 1 to 0, whether
 * from decrementing or reloading" and, for latch 0, "only when the counter decrements to zero"; the
 * first is taken, as it is the one that gives the single IRQ the wiki also describes. A write to
 * $C001 sets the reload flag, so the next clock reloads, and ORs the counter with $80 (Sharp's
 * mask; NEC's are $F0 and $FF) so that it is not 0: only that it is not 0 can be seen. Other
 * submappers (1 MMC6, 2 hard-wired mirroring, 3 MC-ACC with its A12 fall) are run as submapper 0.
 *
 * Choices the wiki leaves open: the registers power on as 0 (R6 and R7 select bank 0; the reset
 * vector is in the last bank, which is fixed), PRG RAM on and writable, IRQs disabled, mirroring
 * the header's until $A000 is written. Bank numbers past the ROM wrap. Boards 118 and 119, the MMC6
 * and the pirate variants are not this.
 *
 * Mappers 74 (https://www.nesdev.org/wiki/INES_Mapper_074) and 191
 * (https://www.nesdev.org/wiki/INES_Mapper_191) are this board with 2 KB of CHR RAM that some CHR
 * bank numbers select instead of the ROM: banks 8 and 9 for 74, any number with bit 7 set for 191.
 * The RAM is not battery-backed here (the wiki does not say). Mapper 191 is the 128 KB CHR ROM
 * board only; its 256 KB form has an outer bank register at $90AA that is not modeled, so it is
 * refused.
 */
class Mmc3 final : public BoardOf<Mmc3> {
public:
    /* A12 must have been low this many PPU dots (3 CPU cycles) for its rise to count. */
    static constexpr std::uint64_t a12_low_dots = 9;

    void ppu_address(std::uint16_t address, std::uint64_t dot) override;
    bool irq_asserted() const override { return irq_; }

private:
    friend class BoardOf<Mmc3>;

    static bool accepts(const Cartridge& cart);
    explicit Mmc3(Cartridge cart) : BoardOf(std::move(cart)) { use_prg_ram(true); }
    void update_banks() override;
    void write_register(std::uint16_t address, std::uint8_t value) override;
    void board_state(StateIo& io) override;

    void clock_counter();
    bool old_irq() const { return cart_.submapper == 4; }
    std::size_t chr_bank(std::uint16_t address) const;
    std::optional<std::size_t> chr_ram_page(std::size_t bank) const;

    std::array<std::uint8_t, 8> bank_{};  // R0-R7
    std::uint8_t select_ = 0;             // the last $8000 write
    std::uint8_t latch_ = 0;
    std::uint8_t counter_ = 0;
    bool reload_ = false;  // $C001 was written since the last clock
    bool irq_enabled_ = false;
    bool irq_ = false;
    bool a12_ = false;
    std::uint64_t a12_fell_ = 0;  // the dot at which A12 was first seen low, while it is low
};

}  // namespace qnes

#endif
