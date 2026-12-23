#include <m6502.h>
#include <qnes.h>

#include <array>
#include <cstdint>
#include <cstring>

#include "test_common.h"

namespace {

bool the_library_reports_the_project_version() {
    CHECK(qnes::version() == "0.1.0");
    return true;
}

/* The CPU library is linked through qnes_core: NOP is opcode $EA and takes two cycles. */
bool the_cpu_library_is_linked() {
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

    m6502_bus_t callbacks() {
        m6502_bus_t bus{};

        bus.context = this;
        bus.read = [](void* context, std::uint16_t address, m6502_access_kind_t) -> std::uint8_t {
            return static_cast<FlatBus*>(context)->memory[address];
        };
        bus.write = [](void* context, std::uint16_t address, std::uint8_t value,
                       m6502_access_kind_t) {
            static_cast<FlatBus*>(context)->memory[address] = value;
        };
        return bus;
    }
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
std::uint64_t run_program(m6502_t& cpu, FlatBus& flat) {
    std::uint64_t ticks = 0;

    flat.memory.fill(0);
    std::copy(program.begin(), program.end(), flat.memory.begin() + program_start);
    flat.memory[0xFFFC] = program_start & 0xFF;
    flat.memory[0xFFFD] = program_start >> 8;
    if (m6502_reset(&cpu) != M6502_OK) {
        return 0;
    }
    while (ticks < 100) {
        m6502_cycle_info_t cycle;
        m6502_tick_result_t result;

        if (m6502_tick(&cpu, &cycle, &result) != M6502_OK) {
            return 0;
        }
        ++ticks;
        if (cycle.sync && cycle.addr == halt) {
            return ticks;
        }
    }
    return 0;
}

/* Reset takes 7 cycles, then SED 2, CLC 2, LDA 2, ADC 2, STA 4, and the JMP's fetch is the 20th. */
bool the_cpu_runs_a_program_on_a_flat_bus() {
    static FlatBus flat;
    m6502_t cpu;
    m6502_registers_t regs;
    std::uint64_t cycles;

    CHECK(qnes::cpu_init(cpu, flat.callbacks()) == M6502_OK);
    CHECK(run_program(cpu, flat) == 20);
    CHECK(m6502_get_registers(&cpu, &regs) == M6502_OK);
    CHECK(m6502_get_cycle_count(&cpu, &cycles) == M6502_OK && cycles == 20);
    CHECK(regs.pc == halt + 1 && regs.sp == 0xFD);
    /* D set (set by SED, kept), I set by reset, U always set; no N, Z, C or V. */
    CHECK(regs.p == 0x2C);
    CHECK(regs.a == 0x0A && flat.memory[result_address] == 0x0A);
    return true;
}

/* The same program on a CPU with decimal mode ends with BCD 10: the option makes the difference. */
bool the_2a03_ignores_decimal_mode() {
    static FlatBus flat;
    m6502_t cpu;
    const m6502_bus_t bus = flat.callbacks();

    CHECK(m6502_init(&cpu, &bus, nullptr) == M6502_OK);
    CHECK(run_program(cpu, flat) == 20);
    CHECK(flat.memory[result_address] == 0x10);
    return true;
}

}  // namespace

int main() {
    const bool passed = the_library_reports_the_project_version() &&
                        the_cpu_library_is_linked() && the_cpu_runs_a_program_on_a_flat_bus() &&
                        the_2a03_ignores_decimal_mode() && test_ines_loader() && test_nrom();

    return passed ? 0 : 1;
}
