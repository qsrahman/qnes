/* Mapper 0: https://www.nesdev.org/wiki/NROM */
#include <nrom.h>
#include <state.h>

namespace qnes {

using namespace board;

bool Nrom::accepts(const Cartridge& cart) {
    return cart.mapper == 0 && (cart.prg.size() == prg_16k || cart.prg.size() == prg_32k) &&
           (cart.chr_ram || cart.chr.size() == chr_8k);
}

/* A 16 KB ROM is smaller than the window, so it repeats in it. */
void Nrom::update_banks() {
    map_prg(prg_start, prg_32k, 0);
    map_chr(0, chr_8k, 0);
}

void Nrom::board_state(StateIo& io) {
    io.value(chr_ram_);
    io.value(prg_ram_);
}

}  // namespace qnes
