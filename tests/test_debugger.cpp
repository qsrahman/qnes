/* The debugger hooks: what an Observer is told, and the Debugger's breakpoints and watchpoints. */
#include <console.h>
#include <debugger.h>

#include <cstdint>
#include <memory>
#include <vector>

#include "test_common.h"

namespace {

using qnes::Access;
using qnes::BusAccess;
using qnes::Console;
using qnes::CycleEvent;
using qnes::Debugger;
using qnes::Master;
using qnes::StopInfo;
using qnes::Tick;
using qnes::Watchpoint;
using qnes::WatchKind;

std::unique_ptr<Console> console_with(const std::vector<std::uint8_t>& program,
                                      const std::vector<std::uint8_t>& nmi_handler = {}) {
    auto nrom = board(program, nmi_handler);
    auto console = nrom ? std::make_unique<Console>(std::move(nrom)) : nullptr;

    if (console) {
        console->ppu().end_write_ignore();  // programs here write the PPU's registers at once
    }
    return console;
}

/* Keeps everything it is told. */
class Recorder : public qnes::Observer {
public:
    void access(const BusAccess& a) override { accesses.push_back(a); }
    void cycle(const CycleEvent& e) override { events.push_back(e); }

    std::vector<BusAccess> accesses;
    std::vector<CycleEvent> events;
};

/* LDX #0; loop: INX; STX $0300; JMP loop. X counts the passes. */
const std::vector<std::uint8_t> counting_loop = {0xA2, 0x00, 0xE8, 0x8E, 0x00,
                                                  0x03, 0x4C, 0x02, 0x80};
constexpr std::uint16_t inx_address = 0x8002;
constexpr std::uint16_t stx_address = 0x8003;

TEST(an_observer_is_told_of_every_cycle_with_the_beam_where_it_ended) {
    auto console = console_with(counting_loop);
    Recorder recorder;

    CHECK(console != nullptr);
    console->set_observer(&recorder);
    for (std::size_t i = 0; i < 500; ++i) {
        const Tick tick = console->tick();

        CHECK(recorder.events.size() == i + 1);
        const CycleEvent& event = recorder.events.back();

        CHECK(event.tick.cycle.cycle == tick.cycle.cycle);
        CHECK(event.tick.cycle.addr == tick.cycle.addr);
        CHECK(event.tick.result == tick.result);
        CHECK(event.scanline == console->ppu().scanline());
        CHECK(event.dot == console->ppu().dot());
    }
    return true;
}

TEST(the_cpus_accesses_are_the_ticks_bus_cycles_in_order) {
    // LDA #$07; STA $0200; LDA $0200; INC $0200; JMP *
    auto console = console_with({0xA9, 0x07, 0x8D, 0x00, 0x02, 0xAD, 0x00, 0x02, 0xEE, 0x00, 0x02,
                                 0x4C, 0x0B, 0x80});
    Recorder recorder;
    std::vector<Tick> ticks;

    CHECK(console != nullptr);
    console->set_observer(&recorder);
    for (int i = 0; i < 300; ++i) {
        ticks.push_back(console->tick());
    }
    CHECK(recorder.accesses.size() == ticks.size());  // no DMA: one access a cycle, reset included
    for (std::size_t i = 0; i < ticks.size(); ++i) {
        const BusAccess& a = recorder.accesses[i];
        const m6502_cycle_info_t& c = ticks[i].cycle;

        CHECK(a.master == Master::cpu);
        CHECK(a.address == c.addr);
        CHECK(a.value == c.data);
        CHECK(a.write == (c.rw == M6502_BUS_WRITE));
        CHECK(a.kind == static_cast<Access>(c.access));
    }
    return true;
}

/* LDA #$A5; STA $0200; LDA #$02; STA $4014; JMP * */
const std::vector<std::uint8_t> oam_dma_program = {0xA9, 0xA5, 0x8D, 0x00, 0x02, 0xA9,
                                                    0x02, 0x8D, 0x14, 0x40, 0x4C, 0x0A, 0x80};

TEST(an_oam_dma_reports_its_own_reads_and_writes_and_the_held_cpu_reports_none) {
    auto console = console_with(oam_dma_program);
    Recorder recorder;

    CHECK(console != nullptr);
    console->set_observer(&recorder);
    Tick tick{};

    do {
        tick = console->tick();
    } while (!(tick.cycle.rw == M6502_BUS_WRITE && tick.cycle.addr == 0x4014));
    recorder.accesses.clear();
    unsigned held = 0;

    for (tick = console->tick(); tick.cycle.held; tick = console->tick()) {
        ++held;
    }
    CHECK(held >= 513);
    /* The held CPU reads went nowhere; what reached the bus was the DMA, and the first cycle after
     * it, the CPU's own. */
    unsigned reads = 0;
    unsigned writes = 0;

    for (std::size_t i = 0; i + 1 < recorder.accesses.size(); ++i) {
        const BusAccess& a = recorder.accesses[i];

        CHECK(a.master == Master::oam_dma);
        if (a.write) {
            CHECK(a.address == 0x2004);
            CHECK(a.value == (writes == 0 ? 0xA5 : 0x00));
            ++writes;
        } else {
            CHECK(a.address == 0x0200 + reads);
            ++reads;
        }
    }
    CHECK(reads == 256 && writes == 256);
    CHECK(recorder.accesses.back().master == Master::cpu);
    return true;
}

TEST(a_dmc_fetch_is_attributed_to_the_dmc) {
    // LDA #$0F; STA $4010; LDA #$00; STA $4012; LDA #$01; STA $4013; LDA #$10; STA $4015; JMP *
    auto console = console_with({0xA9, 0x0F, 0x8D, 0x10, 0x40, 0xA9, 0x00, 0x8D, 0x12, 0x40,
                                 0xA9, 0x01, 0x8D, 0x13, 0x40, 0xA9, 0x10, 0x8D, 0x15, 0x40,
                                 0x4C, 0x14, 0x80});
    Recorder recorder;

    CHECK(console != nullptr);
    console->set_observer(&recorder);
    for (int i = 0; i < 3000; ++i) {
        (void)console->tick();
    }
    const BusAccess* fetch = nullptr;

    for (const BusAccess& a : recorder.accesses) {
        if (a.master == Master::dmc_dma) {
            fetch = &a;
            break;
        }
    }
    CHECK(fetch != nullptr);
    CHECK(!fetch->write);
    CHECK(fetch->kind == Access::data);
    CHECK(fetch->address == 0xC000);  // $4012 = 0: the sample starts at $C000
    return true;
}

TEST(a_breakpoint_stops_the_console_before_its_instruction_runs) {
    auto console = console_with(counting_loop);
    Debugger debugger(*console);

    debugger.add_breakpoint(stx_address);
    console->run_frame();
    CHECK(console->stop_requested());
    CHECK(debugger.stop().reason == StopInfo::Reason::breakpoint);
    CHECK(debugger.stop().address == stx_address);
    m6502_registers_t regs = console->cpu().registers();

    CHECK(regs.pc == stx_address);
    CHECK(regs.x == 1);                         // the INX has run, the STX has not
    CHECK(console->bus().peek(0x0300) == 0);
    CHECK(console->cpu().set_registers(regs));  // between instructions
    const std::uint64_t cycles = console->cpu_cycles();

    console->run_frame();  // still asked to stop: it runs nothing
    CHECK(console->cpu_cycles() == cycles);
    debugger.resume();
    CHECK(!console->stop_requested());
    CHECK(debugger.stop().reason == StopInfo::Reason::none);
    console->run_frame();  // round the loop to the next hit
    regs = console->cpu().registers();
    CHECK(debugger.stop().reason == StopInfo::Reason::breakpoint);
    CHECK(regs.pc == stx_address && regs.x == 2);
    CHECK(console->bus().peek(0x0300) == 1);
    return true;
}

TEST(a_breakpoint_on_the_reset_vector_stops_before_the_first_instruction) {
    auto console = console_with(counting_loop);
    Debugger debugger(*console);

    debugger.add_breakpoint(0x8000);
    console->run_frame();
    CHECK(debugger.stop().reason == StopInfo::Reason::breakpoint);
    CHECK(console->cpu().registers().pc == 0x8000);
    CHECK(console->cpu_cycles() == 7);  // the reset sequence and nothing else
    return true;
}

TEST(a_breakpoint_on_an_nmi_handler_stops_on_entering_it) {
    // LDA #$80; STA $2000; JMP *     handler: INX; RTI
    auto console = console_with({0xA9, 0x80, 0x8D, 0x00, 0x20, 0x4C, 0x05, 0x80}, {0xE8, 0x40});
    Debugger debugger(*console);

    debugger.add_breakpoint(0x9000);
    for (int frame = 0; frame < 3 && !console->stop_requested(); ++frame) {
        console->run_frame();  // a frame ends at line 240; the NMI comes at 241
    }
    CHECK(debugger.stop().reason == StopInfo::Reason::breakpoint);
    CHECK(console->cpu().registers().pc == 0x9000);
    CHECK(console->cpu().registers().x == 0);  // the handler has not run
    return true;
}

TEST(breakpoints_can_be_removed_and_the_frame_then_runs_to_its_end) {
    auto console = console_with(counting_loop);
    Debugger debugger(*console);

    debugger.add_breakpoint(stx_address);
    debugger.add_breakpoint(stx_address);  // a second add changes nothing
    CHECK(debugger.breakpoints().size() == 1);
    debugger.remove_breakpoint(inx_address);  // not there: nothing happens
    debugger.remove_breakpoint(stx_address);
    CHECK(debugger.breakpoints().empty());
    console->run_frame();
    CHECK(!console->stop_requested());
    CHECK(console->ppu().scanline() >= qnes::Ppu::frame_height);
    return true;
}

TEST(a_write_watch_stops_at_the_cycle_of_the_write_even_in_the_middle_of_an_instruction) {
    // INC $0300 does a dummy write of the old value and then the new one: two write cycles.
    auto console = console_with({0xEE, 0x00, 0x03, 0x4C, 0x00, 0x80});
    Debugger debugger(*console);

    debugger.add_watchpoint({0x0300, 0x0300, WatchKind::write});
    console->run_frame();
    CHECK(debugger.stop().reason == StopInfo::Reason::watchpoint);
    const BusAccess& hit = debugger.stop().access;

    CHECK(hit.write && hit.address == 0x0300 && hit.value == 0);
    CHECK(hit.kind == Access::dummy && hit.master == Master::cpu);
    CHECK(debugger.stop().cycle == console->cpu_cycles());  // the cycle just run
    CHECK(!console->cpu().set_registers(console->cpu().registers()));  // mid-instruction
    debugger.resume();
    console->run_frame();  // the next write, of the new value
    CHECK(debugger.stop().access.value == 1);
    CHECK(debugger.stop().access.kind == Access::data);
    return true;
}

TEST(a_read_watch_ignores_writes_and_a_write_watch_ignores_reads) {
    // loop: LDA $0300; JMP loop
    auto reading = console_with({0xAD, 0x00, 0x03, 0x4C, 0x00, 0x80});
    Debugger on_write(*reading);

    on_write.add_watchpoint({0x0300, 0x0300, WatchKind::write});
    reading->run_frame();
    CHECK(on_write.stop().reason == StopInfo::Reason::none);
    CHECK(reading->ppu().scanline() >= qnes::Ppu::frame_height);

    auto writing = console_with(counting_loop);
    Debugger on_read(*writing);

    on_read.add_watchpoint({0x0300, 0x0300, WatchKind::read});
    writing->run_frame();
    CHECK(on_read.stop().reason == StopInfo::Reason::none);

    Debugger& either = on_read;  // the same console, now watching both
    either.add_watchpoint({0x0300, 0x0300, WatchKind::access});
    writing->run_frame();
    CHECK(either.stop().reason == StopInfo::Reason::watchpoint);
    return true;
}

TEST(a_watch_covers_a_range_and_sees_register_reads_and_oam_dma_writes) {
    // loop: BIT $2002; JMP loop
    auto reading = console_with({0x2C, 0x02, 0x20, 0x4C, 0x00, 0x80});
    Debugger status(*reading);

    status.add_watchpoint({0x2000, 0x2007, WatchKind::read});
    reading->run_frame();
    CHECK(status.stop().reason == StopInfo::Reason::watchpoint);
    CHECK(status.stop().access.address == 0x2002 && !status.stop().access.write);

    auto copying = console_with(oam_dma_program);
    Debugger oam(*copying);

    oam.add_watchpoint({0x2004, 0x2004, WatchKind::write});
    copying->run_frame();
    CHECK(oam.stop().reason == StopInfo::Reason::watchpoint);
    CHECK(oam.stop().access.master == Master::oam_dma);
    CHECK(oam.stop().access.value == 0xA5);
    return true;
}

TEST(watchpoints_can_be_removed) {
    auto console = console_with(counting_loop);
    Debugger debugger(*console);
    const Watchpoint watch{0x0300, 0x0300, WatchKind::write};

    debugger.add_watchpoint(watch);
    CHECK(debugger.watchpoints().size() == 1);
    debugger.remove_watchpoint({0x0300, 0x0300, WatchKind::read});  // another kind: not it
    CHECK(debugger.watchpoints().size() == 1);
    debugger.remove_watchpoint(watch);
    CHECK(debugger.watchpoints().empty());
    console->run_frame();
    CHECK(debugger.stop().reason == StopInfo::Reason::none);
    return true;
}

TEST(the_trace_is_called_each_cycle_and_the_first_stop_is_the_one_kept) {
    auto console = console_with(counting_loop);
    Debugger debugger(*console);
    std::uint64_t cycles = 0;

    debugger.set_trace([&cycles](const CycleEvent&) { ++cycles; });
    debugger.add_breakpoint(inx_address);
    debugger.add_watchpoint({0x0300, 0x0300, WatchKind::write});
    console->run_frame();
    CHECK(debugger.stop().reason == StopInfo::Reason::breakpoint);
    CHECK(cycles == console->cpu_cycles());
    debugger.resume();
    debugger.remove_breakpoint(inx_address);
    console->run_frame();
    CHECK(debugger.stop().reason == StopInfo::Reason::watchpoint);
    debugger.set_trace({});  // off again
    const std::uint64_t seen = cycles;

    debugger.resume();
    console->run_frame();
    CHECK(cycles == seen);
    return true;
}

TEST(a_second_hit_before_a_resume_does_not_replace_the_first_stop) {
    auto console = console_with(counting_loop);
    Debugger debugger(*console);

    debugger.add_breakpoint(inx_address);
    debugger.add_watchpoint({0x0300, 0x0300, WatchKind::write});
    console->run_frame();
    CHECK(debugger.stop().reason == StopInfo::Reason::breakpoint);
    const std::uint64_t first = debugger.stop().cycle;

    for (int i = 0; i < 3; ++i) {  // INX, then the STX that the watch sees, then the JMP
        (void)console->step_instruction();
    }
    CHECK(console->bus().peek(0x0300) == 1);
    CHECK(debugger.stop().reason == StopInfo::Reason::breakpoint);
    CHECK(debugger.stop().cycle == first);
    return true;
}

TEST(a_debugger_lets_go_of_the_console_when_it_goes) {
    auto console = console_with(counting_loop);

    {
        Debugger debugger(*console);

        CHECK(console->observer() == &debugger);
        debugger.add_breakpoint(stx_address);
        console->run_frame();
        CHECK(console->stop_requested());
        debugger.resume();
    }
    CHECK(console->observer() == nullptr);
    console->run_frame();  // runs to the frame's end, with nobody watching
    CHECK(!console->stop_requested());
    CHECK(console->ppu().scanline() >= qnes::Ppu::frame_height);
    return true;
}

TEST(a_debugger_that_never_hits_changes_nothing_about_the_machine) {
    // Counts, copies a page by OAM DMA, and loops: the CPU, the DMA and the PPU all run.
    const std::vector<std::uint8_t> program = {0xA9, 0x1E, 0x8D, 0x01, 0x20,  // rendering on
                                               0xE6, 0x10, 0xA9, 0x02, 0x8D, 0x14, 0x40,
                                               0x4C, 0x05, 0x80};
    auto plain = console_with(program);
    auto watched = console_with(program);
    Debugger debugger(*watched);
    std::uint64_t cycles = 0;

    debugger.add_breakpoint(0x1234);
    debugger.add_watchpoint({0x0700, 0x07FF, WatchKind::access});
    debugger.set_trace([&cycles](const CycleEvent&) { ++cycles; });
    for (int i = 0; i < 100000; ++i) {
        const Tick a = plain->tick();
        const Tick b = watched->tick();

        CHECK(a.cycle.addr == b.cycle.addr && a.cycle.data == b.cycle.data);
        CHECK(a.cycle.rw == b.cycle.rw && a.cycle.held == b.cycle.held);
        CHECK(a.result == b.result);
        CHECK(plain->ppu().dot() == watched->ppu().dot());
        CHECK(plain->ppu().scanline() == watched->ppu().scanline());
    }
    CHECK(debugger.stop().reason == StopInfo::Reason::none);
    CHECK(cycles == 100000);
    return true;
}

}  // namespace
