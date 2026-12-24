#ifndef NROM_H
#define NROM_H

#include <mapper.h>

#include <array>
#include <memory>

namespace qnes {

/*
 * Mapper 0. PRG ROM is 16 KB, repeated through $8000 to $FFFF, or 32 KB. CHR is 8 KB of ROM or,
 * when the image has none, of RAM; the nametable arrangement is the header's.
 *
 * It also has 8 KB of PRG RAM at $6000 to $7FFF, whatever the header says. A real NROM board has
 * none (Family BASIC's has a little); it is here because the blargg test ROMs report their result
 * there and are NROM images (PLAN.md, Open decisions).
 */
class Nrom final : public Mapper {
public:
    /* Takes the cartridge; null when it is not an NROM board (another mapper, other sizes). */
    static std::unique_ptr<Nrom> create(Cartridge cart);

    std::optional<std::uint8_t> cpu_read(std::uint16_t address) override;
    void cpu_write(std::uint16_t address, std::uint8_t value) override;
    std::uint8_t ppu_read(std::uint16_t address) override;
    void ppu_write(std::uint16_t address, std::uint8_t value) override;
    Mirroring mirroring() const override;

    void state(StateIo& io) override;

private:
    explicit Nrom(Cartridge cart);

    Cartridge cart_;
    std::array<std::uint8_t, 8192> chr_ram_{};
    std::array<std::uint8_t, 8192> prg_ram_{};
};

}  // namespace qnes

#endif
