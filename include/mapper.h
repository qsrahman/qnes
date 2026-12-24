#ifndef MAPPER_H
#define MAPPER_H

#include <ines.h>
#include <irq_source.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace qnes {

class StateIo;

/*
 * What a cartridge board does, as the console sees it. The CPU side is the cartridge's part of the
 * CPU bus ($4020 to $FFFF); the PPU side is the pattern tables ($0000 to $1FFF).
 */
class Mapper : public IrqSource {
public:
    Mapper() = default;
    Mapper(const Mapper&) = delete;
    Mapper& operator=(const Mapper&) = delete;
    virtual ~Mapper() = default;

    /* Empty when the board puts nothing on the bus at address: an open-bus read. */
    virtual std::optional<std::uint8_t> cpu_read(std::uint16_t address) = 0;
    virtual void cpu_write(std::uint16_t address, std::uint8_t value) = 0;
    virtual std::uint8_t ppu_read(std::uint16_t address) = 0;
    virtual void ppu_write(std::uint16_t address, std::uint8_t value) = 0;
    /* Called once per CPU cycle, after the cycle's bus access. Most boards do not care. */
    virtual void cpu_cycle() {}
    /* Every address the PPU puts on its bus (fetches, and $2006 and $2007 accesses), with the
     * PPU's dot count at that moment; for boards that watch the address lines. Most do not. */
    virtual void ppu_address(std::uint16_t address, std::uint64_t dot) {
        (void)address;
        (void)dot;
    }
    /* Whether the board pulls the CPU's IRQ line low: false but for the boards with a counter. */
    bool irq_asserted() const override { return false; }
    /* The contents of the battery-backed RAM, for the caller to keep between runs; empty when the
     * board has none. */
    virtual std::vector<std::uint8_t> save_ram() const { return {}; }
    /* Puts back what save_ram gave. False, changing nothing, if the board has no such RAM or bytes
     * is not its size. */
    virtual bool load_ram(const std::vector<std::uint8_t>&) { return false; }
    /* The nametable arrangement now: fixed on some boards, set by registers on others. */
    virtual Mirroring mirroring() const = 0;
    /* Saves or loads the board's registers and RAM (state.h), starting with state_cartridge. The
     * ROM is not saved. */
    virtual void state(StateIo& io) = 0;
};

/* The board the image's mapper number names, or null when this has none like it (another mapper,
 * or sizes the board never had). */
std::unique_ptr<Mapper> make_mapper(Cartridge cart);

/* The boards `make_mapper` has, by iNES mapper number: the name of the board, or null for a number
 * it has none for, and all the numbers as text for a message ("0, 1, 2 and 7"). */
const char* board_name(unsigned mapper);
std::string supported_mappers();

}  // namespace qnes

#endif
