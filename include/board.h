#ifndef BOARD_H
#define BOARD_H

#include <ines.h>
#include <mapper.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

/* What the boards share: the sizes and addresses of the cartridge's memory, and the base class
 * that does the rest of a board's work. */
namespace qnes::board {

constexpr std::uint16_t prg_ram_start = 0x6000;
constexpr std::uint16_t prg_start = 0x8000;  // the RAM ends where the ROM starts
constexpr std::size_t prg_8k = 8192;
constexpr std::size_t prg_16k = 16384;
constexpr std::size_t prg_32k = 32768;
constexpr std::size_t chr_1k = 1024;
constexpr std::size_t chr_4k = 4096;
constexpr std::size_t chr_8k = 8192;

/* The 8 KB of CHR RAM that a board owns. */
using Ram8k = std::array<std::uint8_t, 8192>;

}  // namespace qnes::board

namespace qnes {

class StateIo;

/*
 * The base of every board. It owns the image, the CHR RAM and the PRG RAM, and answers every bus
 * access from two tables of pointers: which 8 KB of PRG ROM shows at each quarter of $8000-$FFFF
 * and which 1 KB of CHR (ROM or RAM) shows at each eighth of $0000-$1FFF. A board is its
 * registers and the code that points those tables (`update_banks`); the wrap of a bank number past
 * the ROM and every index into the ROM are the base's, so a board cannot get them wrong.
 *
 * To add a board (ONBOARDING.md has the steps), derive from `BoardOf<YourBoard>` and give it
 *   - `static bool accepts(const Cartridge&)`: whether the image is one this board ever had. The
 *     sizes every board needs (PRG a multiple of 8 KB, CHR RAM or a multiple of 1 KB of CHR ROM)
 *     are already checked; this says the mapper number and the sizes particular to the board.
 *   - `void update_banks()`: from the registers, `map_prg` and `map_chr` every window and set
 *     `mirroring_`. It runs once after the board is made and after a saved state is loaded.
 *   - `void write_register(address, value)`: a write to $8000-$FFFF; call `update_banks` if a
 *     register that it reads changed. A board whose register is lower says `write_low_register`.
 *   - `void board_state(StateIo&)`: its registers and RAM, in a fixed order (after the cartridge).
 * Most boards need nothing else; the hooks below are for the rest.
 */
class Board : public Mapper {
public:
    /* $8000 and up: the PRG window's byte. $6000-$7FFF: the PRG RAM, if the board has it on. Below
     * that, and the RAM when off, nothing is driven. */
    std::optional<std::uint8_t> cpu_read(std::uint16_t address) override;
    /* The PRG RAM when it is on and not write protected; $8000 and up goes to write_register. */
    void cpu_write(std::uint16_t address, std::uint8_t value) override;
    std::uint8_t ppu_read(std::uint16_t address) override;
    /* Lands in a window that shows RAM, and is lost on ROM. */
    void ppu_write(std::uint16_t address, std::uint8_t value) override;
    Mirroring mirroring() const override { return mirroring_; }
    std::vector<std::uint8_t> save_ram() const override;
    bool load_ram(const std::vector<std::uint8_t>& bytes) override;
    /* The cartridge (a mismatch refuses the load), board_state, then update_banks. */
    void state(StateIo& io) final;

protected:
    explicit Board(Cartridge cart);

    /* The sizes every board needs; BoardOf::create checks it before `accepts`. */
    static bool fits(const Cartridge& cart);

    /* Points the PRG windows at address ($8000 to $FFFF, size bytes: 8, 16 or 32 KB) at bank
     * number `bank` of that size. A bank past the end of the ROM wraps, so a ROM smaller than the
     * window repeats in it. */
    void map_prg(std::uint16_t address, std::size_t size, std::size_t bank);
    /* The same for CHR at address ($0000 to $1FFF, size 1, 2, 4 or 8 KB): the ROM, or the 8 KB of
     * RAM when the image has no CHR ROM. */
    void map_chr(std::uint16_t address, std::size_t size, std::size_t bank);
    /* CHR at address from the 8 KB of RAM even if the image has CHR ROM (a board with both). */
    void map_chr_ram(std::uint16_t address, std::size_t size, std::size_t bank);

    /* How many banks of that size the PRG has, or the CHR (ROM, or RAM if none); at least 1. */
    std::size_t prg_banks(std::size_t size) const;
    std::size_t chr_banks(std::size_t size) const;

    /* What reaches a register when the ROM drives the data bus as the CPU writes it: the AND of the
     * two, the ROM's byte being the one at the address written
     * (https://www.nesdev.org/wiki/Bus_conflict). For boards whose NES 2.0 submapper says the
     * conflict happens; the others take value as it is. */
    std::uint8_t with_bus_conflict(std::uint16_t address, std::uint8_t value) const;

    /* Gives the board PRG RAM, 8 KB by default, shown at $6000 on and writable (a register may
     * change that through prg_ram_on_ and prg_ram_protect_), the first 8 KB of it until
     * map_prg_ram says otherwise. It is battery-backed, all of it, when the header says so and
     * battery_backed is true. A board that never calls this leaves $6000-$7FFF open bus. */
    void use_prg_ram(bool battery_backed, std::size_t size = board::prg_8k);
    /* Shows the 8 KB bank of the PRG RAM at $6000; a number past the end wraps. */
    void map_prg_ram(std::size_t bank);
    /* The PRG RAM's bytes, as a state holds them (no length: the cartridge fixes it). */
    void state_prg_ram(StateIo& io);

    virtual void update_banks() = 0;
    virtual void write_register(std::uint16_t address, std::uint8_t value) {
        (void)address;
        (void)value;
    }
    /* A write below $8000 that reaches the cartridge ($4020 to $7FFF), after the PRG RAM has taken
     * its share; for the boards whose register is there (mappers 79 and 140). */
    virtual void write_low_register(std::uint16_t address, std::uint8_t value) {
        (void)address;
        (void)value;
    }
    virtual void board_state(StateIo& io) { (void)io; }

    Cartridge cart_;
    board::Ram8k chr_ram_{};
    std::vector<std::uint8_t> prg_ram_;  // empty until use_prg_ram
    Mirroring mirroring_;  // the header's until the board says otherwise
    bool prg_ram_on_ = false;
    bool prg_ram_protect_ = false;

private:
    void place_chr(std::uint8_t* base, std::size_t total, bool writable, std::uint16_t address,
                   std::size_t size, std::size_t bank);

    std::array<const std::uint8_t*, 4> prg_page_{};  // the 8 KB at $8000, $A000, $C000, $E000
    std::array<std::uint8_t*, 8> chr_page_{};        // the 1 KB at each eighth of the pattern space
    std::array<bool, 8> chr_writable_{};
    std::size_t prg_ram_offset_ = 0;  // of the bank shown at $6000
    bool prg_ram_saved_ = false;
};

/* The factory and the one place a board is made. `create` is null for an image the board does not
 * take, and runs update_banks, so a board's constructor has nothing to do but set its registers. */
template <class Derived>
class BoardOf : public Board {
public:
    static std::unique_ptr<Derived> create(Cartridge cart) {
        if (!fits(cart) || !Derived::accepts(cart)) {
            return nullptr;
        }
        // make_unique cannot reach the private constructor.
        std::unique_ptr<Derived> board(new Derived(std::move(cart)));

        board->update_banks();
        return board;
    }

protected:
    using Board::Board;
};

}  // namespace qnes

#endif
