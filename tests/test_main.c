#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <m6502.h>
#include <qnes.h>

#define CHECK(expression)                                                    \
    do {                                                                     \
        if (!(expression)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expression); \
            return 0;                                                        \
        }                                                                    \
    } while (0)

static int test_the_library_reports_the_project_version(void) {
    CHECK(strcmp(qnes_version(), "0.1.0") == 0);
    return 1;
}

/* The CPU library is linked through qnes_core: NOP is opcode $EA and takes two cycles. */
static int test_the_cpu_library_is_linked(void) {
    const m6502_opcode_info_t* nop = m6502_get_opcode_info(0xEA);

    CHECK(nop != NULL);
    CHECK(nop->min_cycles == 2);
    return 1;
}

#define PROGRAM UINT16_C(0x8000)
#define RESULT UINT16_C(0x0200)
#define HALT UINT16_C(0x8009) /* the JMP that jumps to itself */

/* The whole machine of this step: 64 KB of RAM, with every read and write going straight to it. */
typedef struct {
    uint8_t memory[65536];
} flat_bus_t;

static uint8_t flat_read(void* context, uint16_t address, m6502_access_kind_t kind) {
    (void)kind;
    return ((const flat_bus_t*)context)->memory[address];
}

static void flat_write(void* context, uint16_t address, uint8_t value, m6502_access_kind_t kind) {
    (void)kind;
    ((flat_bus_t*)context)->memory[address] = value;
}

/* Decimal mode is set, so a 6502 with decimal mode adds 9 and 1 as BCD and gets $10. */
static const uint8_t program[] = {
    0xF8,             /* 8000  SED       */
    0x18,             /* 8001  CLC       */
    0xA9, 0x09,       /* 8002  LDA #$09  */
    0x69, 0x01,       /* 8004  ADC #$01  */
    0x8D, 0x00, 0x02, /* 8006  STA $0200 */
    0x4C, 0x09, 0x80  /* 8009  JMP $8009 */
};

/*
 * Resets the CPU and ticks it, counting every tick as the console clock will, until the opcode fetch
 * of the final JMP. Returns the number of ticks, or 0 if something failed or the program never
 * arrived.
 */
static uint64_t run_program(m6502_t* cpu, flat_bus_t* flat) {
    uint64_t ticks = 0;

    memset(flat, 0, sizeof *flat);
    memcpy(&flat->memory[PROGRAM], program, sizeof program);
    flat->memory[0xFFFC] = (uint8_t)PROGRAM;
    flat->memory[0xFFFD] = (uint8_t)(PROGRAM >> 8);
    if (m6502_reset(cpu) != M6502_OK) {
        return 0;
    }
    while (ticks < 100) {
        m6502_cycle_info_t cycle;
        m6502_tick_result_t result;

        if (m6502_tick(cpu, &cycle, &result) != M6502_OK) {
            return 0;
        }
        ++ticks;
        if (cycle.sync && cycle.addr == HALT) {
            return ticks;
        }
    }
    return 0;
}

/* Reset takes 7 cycles, then SED 2, CLC 2, LDA 2, ADC 2, STA 4, and the JMP's fetch is the 20th. */
static int test_the_cpu_runs_a_program_on_a_flat_bus(void) {
    static flat_bus_t flat;
    const m6502_bus_t bus = {.context = &flat, .read = flat_read, .write = flat_write};
    m6502_t cpu;
    m6502_registers_t regs;
    uint64_t cycles;

    CHECK(qnes_cpu_init(&cpu, &bus) == M6502_OK);
    CHECK(run_program(&cpu, &flat) == 20);
    CHECK(m6502_get_registers(&cpu, &regs) == M6502_OK);
    CHECK(m6502_get_cycle_count(&cpu, &cycles) == M6502_OK && cycles == 20);
    CHECK(regs.pc == HALT + 1 && regs.sp == 0xFD);
    /* D set (set by SED, kept), I set by reset, U always set; no N, Z, C or V. */
    CHECK(regs.p == 0x2C);
    CHECK(regs.a == 0x0A && flat.memory[RESULT] == 0x0A);
    return 1;
}

/* The same program on a CPU that has decimal mode ends with BCD 10, which shows the option works. */
static int test_the_2a03_ignores_decimal_mode(void) {
    static flat_bus_t flat;
    const m6502_bus_t bus = {.context = &flat, .read = flat_read, .write = flat_write};
    m6502_t cpu;

    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    CHECK(run_program(&cpu, &flat) == 20);
    CHECK(flat.memory[RESULT] == 0x10);
    return 1;
}

int main(void) {
    if (!test_the_library_reports_the_project_version() || !test_the_cpu_library_is_linked() ||
        !test_the_cpu_runs_a_program_on_a_flat_bus() || !test_the_2a03_ignores_decimal_mode()) {
        return 1;
    }
    return 0;
}
