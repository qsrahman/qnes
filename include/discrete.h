#ifndef DISCRETE_H
#define DISCRETE_H

#include <board.h>

namespace qnes {

/*
 * The boards of a latch and a few gates: one register, written anywhere in $8000 to $FFFF. None of
 * them has bus conflicts (the ROM's value ANDed with the written one) unless the image is NES 2.0
 * and says so: submapper 2 of mappers 2, 3 and 7, where the wiki defines it. Submapper 0 and iNES 1.0
 * images get none, as the wiki gives mapper 7 none, says emulators commonly have none for mapper 2,
 * gives mapper 3 no default, and says mapper 66 has them without saying of which kind (and defines
 * no submapper for it); a game that works with the conflicts writes values the ROM already holds,
 * so it works without.
 * Mapper 148 is the exception: its wiki page says its bus conflicts are the board's, so it has them
 * whatever the header says.
 * None has PRG RAM, so $4020 to $7FFF is open bus. A bank number past the end of the ROM wraps
 * (the wiki does not say what it does), and every board starts on bank 0 (nor is power-on said).
 * Each create returns null when the image is not that board: another mapper, or sizes it never had.
 */

/* Mapper 2, https://www.nesdev.org/wiki/UxROM: $8000 to $BFFF is the 16 KB bank the register
 * names, $C000 to $FFFF the last one. CHR is 8 KB of RAM (or ROM, if the image has it). */
class Uxrom final : public BoardOf<Uxrom> {
private:
    friend class BoardOf<Uxrom>;

    static bool accepts(const Cartridge& cart);
    explicit Uxrom(Cartridge cart) : BoardOf(std::move(cart)) {}
    void update_banks() override;
    void write_register(std::uint16_t address, std::uint8_t value) override;
    void board_state(StateIo& io) override;

    std::size_t bank_ = 0;  // of 16 KB
};

/* Mapper 3, https://www.nesdev.org/wiki/CNROM: 16 or 32 KB of PRG, unbanked, and a register that
 * names the 8 KB of CHR ROM at $0000. Its extra high bits (copy protection) are ignored by the
 * wrap. */
class Cnrom final : public BoardOf<Cnrom> {
private:
    friend class BoardOf<Cnrom>;

    static bool accepts(const Cartridge& cart);
    explicit Cnrom(Cartridge cart) : BoardOf(std::move(cart)) {}
    void update_banks() override;
    void write_register(std::uint16_t address, std::uint8_t value) override;
    void board_state(StateIo& io) override;

    std::size_t bank_ = 0;  // of 8 KB
};

/* Mapper 7, https://www.nesdev.org/wiki/AxROM: one 32 KB PRG bank (bits 0 to 2) over $8000 to
 * $FFFF, 8 KB of CHR RAM, and bit 4 choosing which of the console's two nametables all four
 * addresses show. The wiki does not say which value is which: here 0 is the first (CIRAM A). */
class Axrom final : public BoardOf<Axrom> {
private:
    friend class BoardOf<Axrom>;

    static bool accepts(const Cartridge& cart);
    explicit Axrom(Cartridge cart) : BoardOf(std::move(cart)) { mirroring_ = Mirroring::single_low; }
    void update_banks() override;
    void write_register(std::uint16_t address, std::uint8_t value) override;
    void board_state(StateIo& io) override;

    std::size_t bank_ = 0;  // of 32 KB
};

/* Mapper 66, https://www.nesdev.org/wiki/GxROM (GNROM and MHROM): the register `xxPP xxCC` names
 * the 32 KB of PRG (bits 4 and 5) over $8000 to $FFFF and the 8 KB of CHR ROM (bits 0 and 1) at
 * $0000; the other bits are unused. The header sets the mirroring (the board has solder pads), and
 * there is no PRG RAM and no CHR RAM. A bank number past the ROM wraps, which is what makes the
 * 64 KB PRG of an MHROM take two of its four values. */
class Gxrom final : public BoardOf<Gxrom> {
private:
    friend class BoardOf<Gxrom>;

    static bool accepts(const Cartridge& cart);
    explicit Gxrom(Cartridge cart) : BoardOf(std::move(cart)) {}
    void update_banks() override;
    void write_register(std::uint16_t address, std::uint8_t value) override;
    void board_state(StateIo& io) override;

    std::size_t prg_bank_ = 0;  // of 32 KB
    std::size_t chr_bank_ = 0;  // of 8 KB
};

/* Mapper 148, https://www.nesdev.org/wiki/INES_Mapper_148 (Sachen SA-008-A and Tengen 800008): the
 * register `.... PCCC` names the 32 KB of PRG (bit 3) over $8000 to $FFFF and the 8 KB of CHR ROM
 * (bits 0 to 2) at $0000, the bits of mapper 79, which has them at $4100 to $5FFF. Here it is at
 * $8000 to $FFFF, with bus conflicts. The page says the SA-008-A decodes with the mask $E000 (only
 * $8000 to $9FFF) and the rest with $8000 (all of it): the whole range is taken, which both
 * boards' games work with. It says nothing of mirroring, so the header sets it as for the other
 * boards here, nor of PRG RAM, so there is none. */
class Sa008a final : public BoardOf<Sa008a> {
private:
    friend class BoardOf<Sa008a>;

    static bool accepts(const Cartridge& cart);
    explicit Sa008a(Cartridge cart) : BoardOf(std::move(cart)) {}
    void update_banks() override;
    void write_register(std::uint16_t address, std::uint8_t value) override;
    void board_state(StateIo& io) override;

    std::size_t prg_bank_ = 0;  // of 32 KB
    std::size_t chr_bank_ = 0;  // of 8 KB
};

/* Mapper 11, https://www.nesdev.org/wiki/Color_Dreams: the register `CCCC LLPP` names the 32 KB of
 * PRG (bits 0 and 1) over $8000 to $FFFF and the 8 KB of CHR ROM (bits 4 to 7) at $0000; bits 2 and
 * 3 are the lockout defeat, which emulation does not need. The header sets the mirroring (solder
 * pads). Bus conflicts only on NES 2.0 submapper 2, where all the commercial games are; the page
 * calls submapper 0 unknown and says some prototypes break with the conflicts. */
class ColorDreams final : public BoardOf<ColorDreams> {
private:
    friend class BoardOf<ColorDreams>;

    static bool accepts(const Cartridge& cart);
    explicit ColorDreams(Cartridge cart) : BoardOf(std::move(cart)) {}
    void update_banks() override;
    void write_register(std::uint16_t address, std::uint8_t value) override;
    void board_state(StateIo& io) override;

    std::size_t prg_bank_ = 0;  // of 32 KB
    std::size_t chr_bank_ = 0;  // of 8 KB
};

/* Mapper 34 as BNROM (I-IM), https://www.nesdev.org/wiki/INES_Mapper_034: the register `.... ..PP` names
 * the 32 KB of PRG over $8000 to $FFFF; CHR is 8 KB, RAM or ROM; the header sets the mirroring.
 * The page says the board has bus conflicts, and the other boards here take them from the NES 2.0
 * submapper 2 (BNROM's own number on that page) alone. The page's other board, NINA-001 (CHR ROM
 * over 8 KB, or submapper 1), has its registers over PRG RAM and is refused. */
class Bnrom final : public BoardOf<Bnrom> {
private:
    friend class BoardOf<Bnrom>;

    static bool accepts(const Cartridge& cart);
    explicit Bnrom(Cartridge cart) : BoardOf(std::move(cart)) {}
    void update_banks() override;
    void write_register(std::uint16_t address, std::uint8_t value) override;
    void board_state(StateIo& io) override;

    std::size_t bank_ = 0;  // of 32 KB
};

/* Mapper 71, https://www.nesdev.org/wiki/INES_Mapper_071 (Camerica, Codemasters): $C000 to $FFFF
 * is the register `.... PPPP` naming the 16 KB of PRG at $8000 (the page says the bits vary by
 * chip, 2 to 4; the low four are taken and the wrap does the rest) with the last bank fixed at
 * $C000; CHR is 8 KB of RAM. No bus conflicts. On submapper 1 (Fire Hawk) $8000 to $9FFF is a
 * second register, `...M ....`, choosing which nametable all four addresses show (the page does not
 * say which value is which: 0 is the first, as for AxROM); the mirroring is the header's until it
 * is written, and without the submapper that register does not exist. */
class Camerica final : public BoardOf<Camerica> {
private:
    friend class BoardOf<Camerica>;

    static bool accepts(const Cartridge& cart);
    explicit Camerica(Cartridge cart) : BoardOf(std::move(cart)) {}
    void update_banks() override;
    void write_register(std::uint16_t address, std::uint8_t value) override;
    void board_state(StateIo& io) override;

    std::size_t bank_ = 0;  // of 16 KB
};

/* Mapper 79, https://www.nesdev.org/wiki/INES_Mapper_079 (AVE NINA-03 and NINA-06): the register
 * `.... PCCC` names the 32 KB of PRG (bit 3) over $8000 to $FFFF and the 8 KB of CHR ROM (bits 0
 * to 2) at $0000, the bits of mapper 148. It is written at $4100 to $5FFF, where the address
 * is `010. ...1 .... ....` (A15 clear, A14 and A8 set, A13 clear), and not at $8000 to $FFFF; no bus
 * conflicts, no PRG RAM, and the header sets the mirroring. The FCEUX extra CNROM switch at $8000
 * is not there: the page says it is for games GoodNES mislabeled. */
class Nina006 final : public BoardOf<Nina006> {
private:
    friend class BoardOf<Nina006>;

    static bool accepts(const Cartridge& cart);
    explicit Nina006(Cartridge cart) : BoardOf(std::move(cart)) {}
    void update_banks() override;
    void write_low_register(std::uint16_t address, std::uint8_t value) override;
    void board_state(StateIo& io) override;

    std::size_t prg_bank_ = 0;  // of 32 KB
    std::size_t chr_bank_ = 0;  // of 8 KB
};

/* Mapper 140, https://www.nesdev.org/wiki/INES_Mapper_140 (Jaleco JF-11 and JF-14): GxROM with its
 * register at $6000 to $7FFF, `..PP CCCC`: the 32 KB of PRG (bits 4 and 5) over $8000 to $FFFF and
 * the 8 KB of CHR ROM (bits 0 to 3) at $0000. The registers take the RAM's place, so there is none;
 * the page gives no bus conflicts (there are none here: a write there is not to the ROM) and the
 * header sets the mirroring. */
class Jf11 final : public BoardOf<Jf11> {
private:
    friend class BoardOf<Jf11>;

    static bool accepts(const Cartridge& cart);
    explicit Jf11(Cartridge cart) : BoardOf(std::move(cart)) {}
    void update_banks() override;
    void write_low_register(std::uint16_t address, std::uint8_t value) override;
    void board_state(StateIo& io) override;

    std::size_t prg_bank_ = 0;  // of 32 KB
    std::size_t chr_bank_ = 0;  // of 8 KB
};

/* Mapper 180, https://www.nesdev.org/wiki/INES_Mapper_180 (Crazy Climber): UxROM turned around:
 * $8000 to $BFFF is the first 16 KB of PRG, fixed, and the register `.... .PPP` names the 16 KB at
 * $C000. The page lists the bus conflicts as the board's (its AND gate is what the game relies on),
 * so they apply whatever the header says, as for mapper 148. CHR is 8 KB, RAM or ROM. */
class Uxrom180 final : public BoardOf<Uxrom180> {
private:
    friend class BoardOf<Uxrom180>;

    static bool accepts(const Cartridge& cart);
    explicit Uxrom180(Cartridge cart) : BoardOf(std::move(cart)) {}
    void update_banks() override;
    void write_register(std::uint16_t address, std::uint8_t value) override;
    void board_state(StateIo& io) override;

    std::size_t bank_ = 0;  // of 16 KB
};

}  // namespace qnes

#endif
