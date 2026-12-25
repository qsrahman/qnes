#ifndef NROM_H
#define NROM_H

#include <board.h>

namespace qnes {

/*
 * Mapper 0. PRG ROM is 16 KB, repeated through $8000 to $FFFF, or 32 KB. CHR is 8 KB of ROM or,
 * when the image has none, of RAM; the nametable arrangement is the header's.
 *
 * It also has 8 KB of PRG RAM at $6000 to $7FFF, whatever the header says. A real NROM board has
 * none (Family BASIC's has a little); it is here because the blargg test ROMs report their result
 * there and are NROM images (PLAN.md, Open decisions).
 */
class Nrom final : public BoardOf<Nrom> {
private:
    friend class BoardOf<Nrom>;

    static bool accepts(const Cartridge& cart);
    explicit Nrom(Cartridge cart) : BoardOf(std::move(cart)) { use_prg_ram(false); }
    void update_banks() override;
    void board_state(StateIo& io) override;
};

}  // namespace qnes

#endif
