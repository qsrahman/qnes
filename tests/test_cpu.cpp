/* The Cpu wrapper: that it passes the CPU library's behaviour through unchanged. */
#include <cpu.h>

#include <array>
#include <cstdint>
#include <string_view>
#include <type_traits>
#include <vector>

#include "test_common.h"

namespace {

using qnes::Access;
using qnes::Cpu;

constexpr std::uint16_t program_start = 0x8000;
constexpr std::uint16_t irq_handler = 0x9000;

struct Event {
    std::uint16_t address;
    std::uint8_t value;
    bool write;
    Access kind;
};

/* RAM that remembers every access made to it, and has a peek. */
struct RecordingBus {
    std::array<std::uint8_t, 65536> memory{};
    std::vector<Event> events;

    RecordingBus() {
        memory[0xFFFC] = program_start & 0xFF;
        memory[0xFFFD] = program_start >> 8;
        memory[0xFFFE] = irq_handler & 0xFF;
        memory[0xFFFF] = irq_handler >> 8;
    }

    std::uint8_t read(std::uint16_t address, Access kind) {
        events.push_back({address, memory[address], false, kind});
        return memory[address];
    }
    void write(std::uint16_t address, std::uint8_t value, Access kind) {
        events.push_back({address, value, true, kind});
        memory[address] = value;
    }
    std::uint8_t peek(std::uint16_t address) { return memory[address]; }

    void load(std::uint16_t at, std::initializer_list<std::uint8_t> bytes) {
        std::copy(bytes.begin(), bytes.end(), memory.begin() + at);
    }
};

struct BusWithoutPeek {
    std::uint8_t read(std::uint16_t, Access) { return 0; }
    void write(std::uint16_t, std::uint8_t, Access) {}
};

static_assert(qnes::detail::has_peek<RecordingBus>::value, "a bus with peek is detected");
static_assert(!qnes::detail::has_peek<BusWithoutPeek>::value, "a bus without it is too");

/* Resets and runs the seven reset cycles, which leave the CPU about to fetch at $8000. */
template <class C>
void start(C& cpu) {
    cpu.reset();
    for (int i = 0; i < 7; ++i) {
        (void)cpu.tick();
    }
}

bool the_bus_sees_each_access_with_its_kind() {
    RecordingBus bus;
    Cpu<RecordingBus> cpu(bus);

    bus.load(program_start, {0xA9, 0x42, 0x8D, 0x00, 0x02});  // LDA #$42, STA $0200
    start(cpu);
    /* The reset sequence: two dummy reads, three stack reads, then the vector. */
    CHECK(bus.events.size() == 7);
    CHECK(bus.events[0].kind == Access::dummy && bus.events[1].kind == Access::dummy);
    CHECK(bus.events[2].kind == Access::stack && bus.events[4].kind == Access::stack);
    CHECK(bus.events[5].address == 0xFFFC && bus.events[5].kind == Access::vector);
    CHECK(bus.events[6].address == 0xFFFD && bus.events[6].kind == Access::vector);

    bus.events.clear();
    for (int i = 0; i < 6; ++i) {
        (void)cpu.tick();
    }
    CHECK(bus.events.size() == 6);
    CHECK(bus.events[0].address == 0x8000 && bus.events[0].kind == Access::opcode_fetch);
    CHECK(bus.events[1].address == 0x8001 && bus.events[1].kind == Access::operand_fetch);
    CHECK(bus.events[2].kind == Access::opcode_fetch);
    CHECK(bus.events[5].write && bus.events[5].address == 0x0200 && bus.events[5].value == 0x42);
    CHECK(bus.events[5].kind == Access::data);
    CHECK(bus.memory[0x0200] == 0x42);
    return true;
}

bool tick_step_and_run_count_cycles() {
    RecordingBus bus;
    Cpu<RecordingBus> cpu(bus);

    bus.load(program_start, {0x18, 0x18, 0xEA, 0xEA});  // CLC, CLC, NOP, NOP
    start(cpu);
    CHECK(cpu.cycle_count() == 7);
    const m6502_step_result_t step = cpu.step_instruction();
    CHECK(step.cycles == 2 && step.outcome == M6502_STEP_INSTRUCTION_COMPLETE);
    CHECK(cpu.run(10) == 10 && cpu.cycle_count() == 19);
    return true;
}

bool registers_can_be_set_only_between_instructions() {
    RecordingBus bus;
    Cpu<RecordingBus> cpu(bus);

    bus.load(program_start, {0xEA, 0xEA});
    start(cpu);
    m6502_registers_t regs = cpu.registers();
    CHECK(regs.pc == program_start);
    regs.a = 0x77;
    CHECK(cpu.set_registers(regs));
    CHECK(cpu.registers().a == 0x77);

    (void)cpu.tick();  // the NOP's fetch: now in the middle of an instruction
    regs.a = 0x11;
    CHECK(!cpu.set_registers(regs));
    CHECK(cpu.registers().a == 0x77);
    return true;
}

bool a_snapshot_restores_the_same_run() {
    RecordingBus bus;
    Cpu<RecordingBus> cpu(bus);

    bus.load(program_start, {0xA9, 0x05, 0x69, 0x03, 0x8D, 0x00, 0x02});  // LDA, ADC, STA
    start(cpu);
    (void)cpu.tick();
    (void)cpu.tick();
    (void)cpu.tick();  // mid-way through ADC #
    const m6502_snapshot_t saved = cpu.snapshot();

    (void)cpu.run(10);
    const m6502_registers_t first = cpu.registers();
    const std::uint64_t first_cycles = cpu.cycle_count();

    CHECK(cpu.restore(saved));
    CHECK(cpu.cycle_count() == saved.cycles);
    (void)cpu.run(10);
    const m6502_registers_t second = cpu.registers();
    CHECK(second.a == first.a && second.pc == first.pc && second.p == first.p);
    CHECK(cpu.cycle_count() == first_cycles);

    m6502_snapshot_t impossible = saved;
    impossible.step = 200;  // no instruction has that many cycles
    CHECK(!cpu.restore(impossible));
    CHECK(cpu.cycle_count() == first_cycles);
    return true;
}

bool the_input_lines_reach_the_cpu() {
    RecordingBus bus;
    Cpu<RecordingBus> cpu(bus);

    bus.load(program_start, {0x58, 0xEA, 0xEA, 0xEA});  // CLI, NOP...
    bus.load(irq_handler, {0xEA});
    start(cpu);
    (void)cpu.step_instruction();  // CLI
    cpu.set_irq(true);
    m6502_tick_result_t result = M6502_TICK_PROGRESS;
    for (int i = 0; i < 20 && result != M6502_TICK_INTERRUPT_COMPLETE; ++i) {
        result = cpu.tick().result;
    }
    CHECK(result == M6502_TICK_INTERRUPT_COMPLETE);
    CHECK(cpu.registers().pc == irq_handler);

    /* RDY low holds a read: the tick repeats it and the program counter does not move. */
    cpu.set_rdy(false);
    const std::uint16_t pc = cpu.registers().pc;
    CHECK(cpu.tick().cycle.held);
    CHECK(cpu.registers().pc == pc);
    cpu.set_rdy(true);
    CHECK(!cpu.tick().cycle.held);
    return true;
}

bool a_bus_without_peek_still_works() {
    BusWithoutPeek bus;
    Cpu<BusWithoutPeek> cpu(bus);
    char text[M6502_DISASSEMBLY_SIZE];
    std::uint8_t length = 0;

    cpu.reset();
    CHECK(cpu.tick().cycle.rw == M6502_BUS_READ);
    CHECK(!cpu.jammed());
    /* The disassembler reads through peek, so without one it has to refuse. */
    CHECK(m6502_disassemble(&cpu.raw(), 0x8000, text, sizeof text, &length) == M6502_ERROR_NO_PEEK);
    return true;
}

bool peek_reaches_the_disassembler_and_causes_no_access() {
    RecordingBus bus;
    Cpu<RecordingBus> cpu(bus);
    char text[M6502_DISASSEMBLY_SIZE];
    std::uint8_t length = 0;

    bus.load(program_start, {0xA9, 0x42});
    CHECK(m6502_disassemble(&cpu.raw(), program_start, text, sizeof text, &length) == M6502_OK);
    CHECK(std::string_view(text) == "LDA #$42" && length == 2);
    CHECK(bus.events.empty());
    return true;
}

}  // namespace

bool test_cpu() {
    return the_bus_sees_each_access_with_its_kind() && tick_step_and_run_count_cycles() &&
           registers_can_be_set_only_between_instructions() && a_snapshot_restores_the_same_run() &&
           the_input_lines_reach_the_cpu() && a_bus_without_peek_still_works() &&
           peek_reaches_the_disassembler_and_causes_no_access();
}
