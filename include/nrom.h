#ifndef NROM_H
#define NROM_H

#include <board.h>

namespace qnes {

/*
 * Mapper 0. PRG ROM is 16 KB, repeated through $8000 to $FFFF, or 32 KB. CHR is 8 KB of ROM or,
 * when the image has none, of RAM; the nametable arrangement is the header's.
 *
 * There is no PRG RAM: $4020 to $7FFF is open bus, as on the real board (Family BASIC's has a
 * little; that is not modeled). The blargg test ROMs report their result at $6000 all the same;
 * qnes_blargg gives them the RAM (tests/blargg.cpp).
 */
class Nrom final : public BoardOf<Nrom> {
private:
    friend class BoardOf<Nrom>;

    static bool accepts(const Cartridge& cart);
    explicit Nrom(Cartridge cart) : BoardOf(std::move(cart)) {}
    void update_banks() override;
    void board_state(StateIo& io) override;
};

}  // namespace qnes

#endif
