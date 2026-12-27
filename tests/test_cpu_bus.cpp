/* The CPU's memory map. */
#include <cpu_bus.h>
#include <nrom.h>
#include <qnes.h>

#include <cstdint>
#include <initializer_list>
#include <memory>
#include <optional>
#include <vector>

#include "test_common.h"

namespace {

using qnes::Access;
using qnes::Cpu;
using qnes::CpuBus;
using qnes::Nrom;
using qnes::Ppu;

constexpr Access kind = Access::data;

using Addresses = std::initializer_list<std::uint16_t>;

TEST(ram_is_repeated_every_800) {
    auto nrom = board({});
    Ppu ppu;
    CpuBus bus(*nrom, ppu);

    CHECK(nrom != nullptr);
    bus.write(0x0000, 0x11, kind);
    bus.write(0x07FF, 0x22, kind);
    bus.write(0x0123, 0x33, kind);
    for (const std::uint16_t base : Addresses{0x0000, 0x0800, 0x1000, 0x1800}) {
        CHECK(bus.read(static_cast<std::uint16_t>(base + 0x0000), kind) == 0x11);
        CHECK(bus.read(static_cast<std::uint16_t>(base + 0x07FF), kind) == 0x22);
        CHECK(bus.read(static_cast<std::uint16_t>(base + 0x0123), kind) == 0x33);
    }
    /* A write through a mirror lands in the one RAM, and the neighbours are untouched. */
    bus.write(0x1801, 0x44, kind);
    CHECK(bus.read(0x0001, kind) == 0x44);
    CHECK(bus.read(0x0000, kind) == 0x11 && bus.read(0x0002, kind) == 0);
    return true;
}

TEST(a_poke_sets_ram_through_its_mirrors_and_does_nothing_else) {
    auto nrom = board({});
    Ppu ppu;
    CpuBus bus(*nrom, ppu);

    bus.write(0x0000, 0x5A, kind);  // the data bus now holds $5A
    CHECK(bus.poke(0x0010, 0x11));
    CHECK(bus.poke(0x1810, 0x22));  // the same byte, through a mirror
    CHECK(bus.peek(0x0010) == 0x22);
    CHECK(bus.data_bus() == 0x5A);
    CHECK(bus.poke(0x1FFF, 0x33) && bus.peek(0x07FF) == 0x33);
    /* Not RAM: refused, and nothing is written (the register and the cartridge are not touched). */
    CHECK(!bus.poke(0x2000, 0xFF));
    CHECK(!bus.poke(0x4016, 0xFF));
    CHECK(!bus.poke(0x8000, 0xFF));
    CHECK(ppu.ctrl() == 0);
    return true;
}

/*
 * Whether address holds a value: write one, read the cartridge's different byte, then read address
 * again. RAM still has the value; anything that drives nothing returns the byte just read instead.
 */
bool remembers(CpuBus& bus, std::uint16_t address) {
    bus.write(address, 0x5A, kind);
    (void)bus.read(0xBFF0, kind);  // 0xEA, the latch's new value
    return bus.read(address, kind) == 0x5A;
}

TEST(the_map_has_its_boundaries_where_it_should) {
    auto nrom = board({});
    Ppu ppu;
    CpuBus bus(*nrom, ppu);

    CHECK(nrom != nullptr);
    CHECK(remembers(bus, 0x0000) && remembers(bus, 0x07FF) && remembers(bus, 0x0800));
    CHECK(remembers(bus, 0x1FFF));
    /* Past the PPU, the APU and unused I/O windows, up to the cartridge: nothing is stored. (Not
     * the PPU's window: a write to its registers is remembered by its own latch.) */
    for (const std::uint16_t address : Addresses{0x4000, 0x4015, 0x4017, 0x4018, 0x401F, 0x4020,
                                                 0x5000, 0x5FFF}) {
        CHECK(!remembers(bus, address));
    }
    /* NROM has no PRG RAM, and its ROM does not store. */
    CHECK(!remembers(bus, 0x6000) && !remembers(bus, 0x7FFF));
    CHECK(!remembers(bus, 0x8000));
    return true;
}

TEST(unmapped_reads_return_the_last_value_on_the_bus) {
    auto nrom = board({});
    Ppu ppu;
    CpuBus bus(*nrom, ppu);

    CHECK(nrom != nullptr);
    bus.write(0x0010, 0x77, kind);
    CHECK(bus.read(0x0010, kind) == 0x77 && bus.data_bus() == 0x77);
    /* Reads of unmapped space leave the latch as it was, however often they happen. */
    for (const std::uint16_t address : Addresses{0x5000, 0x5800, 0x4018, 0x4020, 0x5FFF}) {
        CHECK(bus.read(address, kind) == 0x77);
        CHECK(bus.data_bus() == 0x77);
    }
    /* Each driven read replaces it: RAM, then the cartridge. */
    bus.write(0x0011, 0x88, kind);
    CHECK(bus.read(0x0011, kind) == 0x88 && bus.read(0x5000, kind) == 0x88);
    CHECK(bus.read(0xBFF0, kind) == 0xEA && bus.read(0x5000, kind) == 0xEA);
    return true;
}

TEST(a_write_puts_its_value_on_the_bus_wherever_it_goes) {
    auto nrom = board({});
    Ppu ppu;
    CpuBus bus(*nrom, ppu);

    CHECK(nrom != nullptr);
    for (const std::uint16_t address : Addresses{0x0300, 0x2000, 0x4014, 0x4018, 0x8000}) {
        bus.write(address, 0x3C, kind);
        CHECK(bus.data_bus() == 0x3C);
        bus.write(0x0000, 0x00, kind);
        CHECK(bus.data_bus() == 0);
    }
    /* A write into the APU placeholder and the ROM changes no memory. */
    bus.write(0x0000, 0x99, kind);
    bus.write(0x4000, 0x02, kind);
    bus.write(0x8000, 0x03, kind);
    CHECK(bus.read(0x0000, kind) == 0x99 && bus.read(0x8000, kind) == 0xEA);
    return true;
}

TEST(the_cartridge_answers_from_4020_up) {
    auto nrom = board({0x12, 0x34});
    Ppu ppu;
    CpuBus bus(*nrom, ppu);

    CHECK(nrom != nullptr);
    CHECK(bus.read(0x8000, kind) == 0x12 && bus.read(0x8001, kind) == 0x34);
    CHECK(bus.read(0xC000, kind) == 0x12);  // the 16 KB bank repeats
    CHECK(bus.read(0xFFFC, kind) == 0x00 && bus.read(0xFFFD, kind) == 0x80);
    return true;
}

/* A peek returns what a read would, and changes nothing: not the bus latch, not the PPU. */
TEST(peek_reads_without_effects) {
    auto nrom = board({0x12});
    Ppu ppu;
    ppu.end_write_ignore();
    CpuBus bus(*nrom, ppu);

    CHECK(nrom != nullptr);
    bus.write(0x0010, 0x77, kind);
    bus.write(0x2005, 0x10, kind);  // the first of the pair: the write toggle is set
    CHECK(ppu.write_toggle());
    CHECK(bus.read(0x0010, kind) == 0x77);  // the latch is now $77

    CHECK(bus.peek(0x0810) == 0x77);  // RAM, through its repeat
    CHECK(bus.peek(0x8000) == 0x12);
    CHECK(bus.peek(0x2002) == 0x77 && ppu.write_toggle());  // a read would have cleared it
    CHECK(bus.peek(0x5000) == 0x77 && bus.peek(0x6000) == 0x77);  // nothing drives the bus there
    CHECK(bus.data_bus() == 0x77);
    return true;
}

/* The PPU's window: eight registers repeated to $3FFF, reached through the bus. */
TEST(the_ppu_window_is_eight_registers_repeated_to_3fff) {
    auto nrom = board({});
    Ppu ppu;
    ppu.end_write_ignore();
    CpuBus bus(*nrom, ppu);

    CHECK(nrom != nullptr);
    bus.write(0x2000, 0x81, kind);
    bus.write(0x2001, 0x1E, kind);
    CHECK(ppu.ctrl() == 0x81 && ppu.mask() == 0x1E);
    /* The same registers at every repeat, to the last one: $2008 is $2000, $3FF9 is $2001. */
    bus.write(0x2008, 0x10, kind);
    bus.write(0x3FF9, 0x08, kind);
    CHECK(ppu.ctrl() == 0x10 && ppu.mask() == 0x08);
    /* $3456 is $2006: it toggles the write toggle, as $2006 does. */
    CHECK(!ppu.write_toggle());
    bus.write(0x3456, 0x00, kind);
    CHECK(ppu.write_toggle());

    /* The reads repeat too: the status register, with its flag, at every one of its addresses. */
    for (const std::uint16_t address : Addresses{0x2002, 0x200A, 0x2FFA, 0x3FFA}) {
        Ppu raised;
        raised.end_write_ignore();
        CpuBus other(*nrom, raised);

        for (unsigned i = 0; i < 241 * Ppu::dots_per_line + 1; ++i) {
            raised.tick();
        }
        CHECK(raised.vblank());
        CHECK((other.read(address, kind) & 0x80) != 0);
        CHECK(!raised.vblank());
    }
    return true;
}

/* A read of the PPU puts what the PPU returns on the CPU's bus, not the CPU's old value. */
TEST(a_ppu_read_is_what_the_ppu_returns_and_loads_the_bus) {
    auto nrom = board({});
    Ppu ppu;
    CpuBus bus(*nrom, ppu);

    CHECK(nrom != nullptr);
    bus.write(0x0000, 0x11, kind);
    bus.write(0x2000, 0x5A, kind);  // the PPU's latch is 5A, the CPU's bus 5A
    bus.write(0x0001, 0x22, kind);  // the CPU's bus is 22 now, the PPU's still 5A
    CHECK(bus.read(0x2005, kind) == 0x5A);  // a write-only port: the PPU's latch
    CHECK(bus.data_bus() == 0x5A);
    CHECK(bus.read(0x3FFD, kind) == 0x5A);  // $3FFD is register 5
    return true;
}

/* A board that answers everywhere in its space, with its address's low byte, and logs writes. */
class ProbeMapper final : public qnes::Mapper {
public:
    std::vector<std::uint16_t> writes;

    std::optional<std::uint8_t> cpu_read(std::uint16_t address) override {
        return static_cast<std::uint8_t>(address & 0xFF);
    }
    void cpu_write(std::uint16_t address, std::uint8_t) override { writes.push_back(address); }
    std::uint8_t ppu_read(std::uint16_t) override { return 0; }
    void ppu_write(std::uint16_t, std::uint8_t) override {}
    qnes::Mirroring mirroring() const override { return qnes::Mirroring::horizontal; }
    void state(qnes::StateIo&) override {}
};

/* NROM answers nothing below $8000, so only a board that does shows where the cartridge starts. */
TEST(the_cartridge_gets_exactly_the_space_from_4020) {
    ProbeMapper probe;
    Ppu ppu;
    CpuBus bus(probe, ppu);

    bus.write(0x0000, 0x6B, kind);
    CHECK(bus.read(0x401F, kind) == 0x6B);  // not the cartridge's: the latch
    CHECK(bus.read(0x4020, kind) == 0x20);
    CHECK(bus.read(0x5FFF, kind) == 0xFF && bus.read(0x6000, kind) == 0x00);
    CHECK(bus.read(0xFFFF, kind) == 0xFF);

    probe.writes.clear();
    for (const std::uint16_t address : Addresses{0x0000, 0x1FFF, 0x2000, 0x3FFF, 0x4000, 0x4017,
                                                 0x4018, 0x401F}) {
        bus.write(address, 0x01, kind);
    }
    CHECK(probe.writes.empty());
    bus.write(0x4020, 0x01, kind);
    bus.write(0xFFFF, 0x01, kind);
    CHECK((probe.writes == std::vector<std::uint16_t>{0x4020, 0xFFFF}));
    return true;
}

/* The CPU itself on the bus: the program is in the cartridge, the data goes through the map. */
TEST(the_cpu_sees_the_map_through_its_accesses) {
    auto nrom = board({
        0xA9, 0x42,        /* 8000  LDA #$42   */
        0x8D, 0x00, 0x08,  /* 8002  STA $0800  (RAM, its first mirror) */
        0xAD, 0x00, 0x00,  /* 8005  LDA $0000  */
        0xAE, 0x00, 0x50,  /* 8008  LDX $5000  (nothing there: the high address byte) */
        0xAC, 0x34, 0x12,  /* 800B  LDY $1234  (RAM, the mirror of $0234) */
    });
    Ppu ppu;
    CpuBus bus(*nrom, ppu);
    Cpu<CpuBus> cpu(bus, qnes::ricoh_2a03_config());

    CHECK(nrom != nullptr);
    cpu.reset();
    for (int i = 0; i < 7; ++i) {
        (void)cpu.tick();
    }
    CHECK(cpu.registers().pc == 0x8000);
    (void)cpu.step_instruction();
    (void)cpu.step_instruction();
    bus.write(0x0234, 0x6E, kind);  // a byte for the last read to find through its mirror
    bus.write(0x0001, 0x00, kind);  // (and nothing else near it)
    (void)cpu.step_instruction();
    CHECK(cpu.registers().a == 0x42);
    (void)cpu.step_instruction();
    CHECK(cpu.registers().x == 0x50);
    (void)cpu.step_instruction();
    CHECK(cpu.registers().y == 0x6E);
    return true;
}

}  // namespace
