#ifndef DISCRETE_H
#define DISCRETE_H

#include <mapper.h>

#include <array>
#include <memory>

namespace qnes {

/*
 * The boards of a latch and a few gates: one register, written anywhere in $8000 to $FFFF. None of
 * them models bus conflicts (the ROM's value ANDed with the written one): the wiki gives mapper 7
 * no conflicts, says emulators commonly have none for mapper 2, and gives mapper 3 no default; a
 * game that works with the conflicts writes values the ROM already holds, so it works without.
 * None has PRG RAM, so $4020 to $7FFF is open bus. A bank number past the end of the ROM wraps
 * (the wiki does not say what it does), and every board starts on bank 0 (nor is power-on said).
 * Each create returns null when the image is not that board: another mapper, or sizes it never had.
 */

/* Mapper 2, https://www.nesdev.org/wiki/UxROM: $8000 to $BFFF is the 16 KB bank the register
 * names, $C000 to $FFFF the last one. CHR is 8 KB of RAM (or ROM, if the image has it). */
class Uxrom final : public Mapper {
public:
    static std::unique_ptr<Uxrom> create(Cartridge cart);

    std::optional<std::uint8_t> cpu_read(std::uint16_t address) override;
    void cpu_write(std::uint16_t address, std::uint8_t value) override;
    std::uint8_t ppu_read(std::uint16_t address) override;
    void ppu_write(std::uint16_t address, std::uint8_t value) override;
    Mirroring mirroring() const override { return cart_.mirroring; }

    void state(StateIo& io) override;

private:
    explicit Uxrom(Cartridge cart);

    Cartridge cart_;
    std::array<std::uint8_t, 8192> chr_ram_{};
    std::size_t bank_ = 0;  // of 16 KB
};

/* Mapper 3, https://www.nesdev.org/wiki/CNROM: 16 or 32 KB of PRG, unbanked, and a register that
 * names the 8 KB of CHR ROM at $0000. Its extra high bits (copy protection) are ignored by the
 * wrap. */
class Cnrom final : public Mapper {
public:
    static std::unique_ptr<Cnrom> create(Cartridge cart);

    std::optional<std::uint8_t> cpu_read(std::uint16_t address) override;
    void cpu_write(std::uint16_t address, std::uint8_t value) override;
    std::uint8_t ppu_read(std::uint16_t address) override;
    void ppu_write(std::uint16_t, std::uint8_t) override {}
    Mirroring mirroring() const override { return cart_.mirroring; }

    void state(StateIo& io) override;

private:
    explicit Cnrom(Cartridge cart);

    Cartridge cart_;
    std::size_t bank_ = 0;  // of 8 KB
};

/* Mapper 7, https://www.nesdev.org/wiki/AxROM: one 32 KB PRG bank (bits 0 to 2) over $8000 to
 * $FFFF, 8 KB of CHR RAM, and bit 4 choosing which of the console's two nametables all four
 * addresses show. The wiki does not say which value is which: here 0 is the first (CIRAM A). */
class Axrom final : public Mapper {
public:
    static std::unique_ptr<Axrom> create(Cartridge cart);

    std::optional<std::uint8_t> cpu_read(std::uint16_t address) override;
    void cpu_write(std::uint16_t address, std::uint8_t value) override;
    std::uint8_t ppu_read(std::uint16_t address) override;
    void ppu_write(std::uint16_t address, std::uint8_t value) override;
    Mirroring mirroring() const override { return mirroring_; }

    void state(StateIo& io) override;

private:
    explicit Axrom(Cartridge cart);

    Cartridge cart_;
    std::array<std::uint8_t, 8192> chr_ram_{};
    std::size_t bank_ = 0;  // of 32 KB
    Mirroring mirroring_ = Mirroring::single_low;
};

}  // namespace qnes

#endif
