#include <m6502.h>
#include <cpu.h>
#include <qnes.h>

#include <array>
#include <cstdint>
#include <cstring>

#include "test_common.h"

namespace {

TEST(the_library_reports_the_project_version) {
    CHECK(qnes::version() == "0.11.0");
    return true;
}

/* The CPU library is linked through qnes_core: NOP is opcode $EA and takes two cycles. */
TEST(the_cpu_library_is_linked) {
    const m6502_opcode_info_t* nop = m6502_get_opcode_info(0xEA);

    CHECK(nop != nullptr);
    CHECK(nop->min_cycles == 2);
    return true;
}

constexpr std::uint16_t program_start = 0x8000;
constexpr std::uint16_t result_address = 0x0200;
constexpr std::uint16_t halt = 0x8009;  // the JMP that jumps to itself

/* The whole machine of this step: 64 KB of RAM, with every read and write going straight to it. */
struct FlatBus {
    std::array<std::uint8_t, 65536> memory{};

    std::uint8_t read(std::uint16_t address, qnes::Access) { return memory[address]; }
    void write(std::uint16_t address, std::uint8_t value, qnes::Access) { memory[address] = value; }
};

/* Decimal mode is set, so a 6502 with decimal mode adds 9 and 1 as BCD and gets $10. */
constexpr std::array<std::uint8_t, 12> program = {
    0xF8,              /* 8000  SED       */
    0x18,              /* 8001  CLC       */
    0xA9, 0x09,        /* 8002  LDA #$09  */
    0x69, 0x01,        /* 8004  ADC #$01  */
    0x8D, 0x00, 0x02,  /* 8006  STA $0200 */
    0x4C, 0x09, 0x80   /* 8009  JMP $8009 */
};

/*
 * Resets the CPU and ticks it, counting every tick as the console clock will, until the opcode
 * fetch of the final JMP. Returns the number of ticks, or 0 if something failed or the program
 * never arrived.
 */
std::uint64_t run_program(qnes::Cpu<FlatBus>& cpu, FlatBus& flat) {
    std::uint64_t ticks = 0;

    flat.memory.fill(0);
    std::copy(program.begin(), program.end(), flat.memory.begin() + program_start);
    flat.memory[0xFFFC] = program_start & 0xFF;
    flat.memory[0xFFFD] = program_start >> 8;
    cpu.reset();
    while (ticks < 100) {
        const qnes::Tick tick = cpu.tick();

        ++ticks;
        if (tick.cycle.sync && tick.cycle.addr == halt) {
            return ticks;
        }
    }
    return 0;
}

/* Reset takes 7 cycles, then SED 2, CLC 2, LDA 2, ADC 2, STA 4, and the JMP's fetch is the 20th. */
TEST(the_cpu_runs_a_program_on_a_flat_bus) {
    static FlatBus flat;
    qnes::Cpu<FlatBus> cpu(flat, qnes::ricoh_2a03_config());

    CHECK(run_program(cpu, flat) == 20);
    const m6502_registers_t regs = cpu.registers();
    CHECK(cpu.cycle_count() == 20);
    CHECK(regs.pc == halt + 1 && regs.sp == 0xFD);
    /* D set (set by SED, kept), I set by reset, U always set; no N, Z, C or V. */
    CHECK(regs.p == 0x2C);
    CHECK(regs.a == 0x0A && flat.memory[result_address] == 0x0A);
    return true;
}

/* The same program on a CPU with decimal mode ends with BCD 10: the option makes the difference. */
TEST(the_2a03_ignores_decimal_mode) {
    static FlatBus flat;
    qnes::Cpu<FlatBus> cpu(flat);

    CHECK(run_program(cpu, flat) == 20);
    CHECK(flat.memory[result_address] == 0x10);
    return true;
}

/* LXA #n ($AB) with the 2A03's magic value of $FF loads A and X with n whatever A held. */
TEST(the_2a03_lxa_loads_the_operand_into_a_and_x) {
    static FlatBus flat;
    qnes::Cpu<FlatBus> cpu(flat, qnes::ricoh_2a03_config());
    const std::array<std::uint8_t, 10> lxa = {0xA9, 0x0F, 0xAB, 0xF3, 0x8D, 0x00, 0x02,
                                              0x4C, 0x07, 0x80};

    flat.memory.fill(0);
    std::copy(lxa.begin(), lxa.end(), flat.memory.begin() + program_start);
    flat.memory[0xFFFC] = program_start & 0xFF;
    flat.memory[0xFFFD] = program_start >> 8;
    cpu.reset();
    for (unsigned i = 0; i < 40; ++i) {
        (void)cpu.tick();
    }
    CHECK(cpu.registers().a == 0xF3 && cpu.registers().x == 0xF3);
    CHECK(flat.memory[0x0200] == 0xF3);
    return true;
}

}  // namespace

int main() {
    unsigned failed = 0;

    for (const TestCase& test : registry()) {
        if (!test.run()) {
            std::fprintf(stderr, "FAILED: %s\n", test.name);
            ++failed;
        }
    }
    std::printf("%zu tests, %u failed\n", registry().size(), failed);
    return failed == 0 ? 0 : 1;
}
