/* Save states: StateIo, the file frame, and the console and every board saved and loaded back. */
#include <apu.h>
#include <console.h>
#include <mapper.h>
#include <state.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <vector>

#include "test_common.h"

namespace {

using qnes::Cartridge;
using qnes::Console;
using qnes::Mapper;
using qnes::StateIo;

TEST(state_io_gives_back_what_it_was_given) {
    std::vector<std::uint8_t> bytes;
    StateIo out(bytes);
    std::uint8_t a = 0xA5;
    std::uint16_t b = 0x1234;
    std::uint64_t c = 0x0102030405060708ULL;
    bool yes = true;
    bool no = false;
    std::array<std::uint16_t, 3> list = {1, 2, 0xFFFF};

    out.value(a);
    out.value(b);
    out.value(c);
    out.value(yes);
    out.value(no);
    out.value(list);
    CHECK(out.ok() && out.done() && bytes.size() == 1 + 2 + 8 + 1 + 1 + 6);
    CHECK(bytes[1] == 0x34 && bytes[2] == 0x12);  // little-endian

    std::uint8_t a2 = 0;
    std::uint16_t b2 = 0;
    std::uint64_t c2 = 0;
    bool yes2 = false;
    bool no2 = true;
    std::array<std::uint16_t, 3> list2{};
    StateIo in(bytes.data(), bytes.size());

    in.value(a2);
    in.value(b2);
    in.value(c2);
    in.value(yes2);
    in.value(no2);
    in.value(list2);
    CHECK(in.done());
    CHECK(a2 == a && b2 == b && c2 == c && yes2 && !no2 && list2 == list);
    return true;
}

/* The mixer indexes its tables with a channel's level, so a state must not load one past them. */
template <class Channel>
std::vector<std::uint8_t> saved_bytes(Channel& channel) {
    std::vector<std::uint8_t> bytes;
    StateIo out(bytes);

    channel.state(out);
    return bytes;
}

/* Loads bytes into a channel made by make; true if the reader took all of them. */
template <class Channel, class Make>
bool loads(Make make, const std::vector<std::uint8_t>& bytes) {
    Channel channel = make();
    StateIo in(bytes.data(), bytes.size());

    channel.state(in);
    return in.done();
}

/* Two channels that differ in one level only give states that differ in one byte, which is that
 * level: it loads below the limit and is refused at it and above. */
template <class Channel, class Make>
bool level_is_bounded(Make make, std::uint8_t write_a, std::uint8_t write_b, unsigned reg,
                      unsigned limit) {
    Channel a = make();
    Channel b = make();

    a.write(reg, write_a);
    b.write(reg, write_b);
    std::vector<std::uint8_t> bytes = saved_bytes(a);
    const std::vector<std::uint8_t> other = saved_bytes(b);
    std::size_t at = bytes.size();
    unsigned differing = 0;

    if (bytes.size() != other.size()) {
        return false;
    }
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        if (bytes[i] != other[i]) {
            at = i;
            ++differing;
        }
    }
    if (differing != 1 || !loads<Channel>(make, bytes)) {
        return false;
    }
    bytes[at] = static_cast<std::uint8_t>(limit - 1);
    if (!loads<Channel>(make, bytes)) {
        return false;
    }
    for (const unsigned bad : {limit, limit + 1, 255U}) {
        bytes[at] = static_cast<std::uint8_t>(bad);
        if (loads<Channel>(make, bytes)) {
            return false;
        }
    }
    return true;
}

TEST(a_channel_level_past_what_the_mixer_tables_hold_is_refused) {
    const auto pulse = [] { return qnes::Pulse(true); };
    const auto noise = [] { return qnes::Noise(); };
    const auto dmc = [] { return qnes::Dmc(); };

    CHECK((level_is_bounded<qnes::Pulse>(pulse, 0x13, 0x14, 0, 16)));  // constant volume 3 and 4
    CHECK((level_is_bounded<qnes::Noise>(noise, 0x13, 0x14, 0, 16)));
    CHECK((level_is_bounded<qnes::Dmc>(dmc, 5, 6, 1, 128)));  // $4011
    qnes::Envelope envelope;
    std::vector<std::uint8_t> bytes = saved_bytes(envelope);

    CHECK(bytes.size() == 3);  // start, divider, decay
    bytes[2] = 15;
    CHECK(loads<qnes::Envelope>([] { return qnes::Envelope(); }, bytes));
    bytes[2] = 16;
    CHECK(!loads<qnes::Envelope>([] { return qnes::Envelope(); }, bytes));
    return true;
}

TEST(a_reader_fails_when_short_or_when_a_value_is_out_of_range) {
    const std::vector<std::uint8_t> bytes = {1, 2, 3};
    std::uint32_t wide = 0;
    StateIo short_read(bytes.data(), bytes.size());

    short_read.value(wide);
    CHECK(!short_read.ok() && !short_read.done());

    std::uint8_t first = 0;
    StateIo leftover(bytes.data(), bytes.size());

    leftover.value(first);
    CHECK(leftover.ok() && !leftover.done());  // bytes still unread

    std::uint8_t index = 0;
    StateIo bounds(bytes.data(), bytes.size());

    bounds.bounded(index, 2);  // 1 is below 2
    CHECK(bounds.ok());
    bounds.bounded(index, 2);  // 2 is not
    CHECK(!bounds.ok());

    bool flag = false;
    const std::vector<std::uint8_t> two = {2};
    StateIo not_a_bool(two.data(), two.size());

    not_a_bool.value(flag);
    CHECK(!not_a_bool.ok());

    enum class Kind : std::uint8_t { a, b, c };
    Kind kind = Kind::a;
    const std::vector<std::uint8_t> three = {3};
    StateIo not_a_kind(three.data(), three.size());

    not_a_kind.choice(kind, Kind::c);
    CHECK(!not_a_kind.ok() && kind == Kind::a);
    return true;
}

TEST(a_state_file_is_a_header_and_a_payload_that_must_be_whole) {
    const std::vector<std::uint8_t> payload = {9, 8, 7, 6, 5};
    std::vector<std::uint8_t> file = qnes::frame_state(payload);
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;

    CHECK(file.size() == 16 + payload.size());
    CHECK(qnes::unframe_state(file, data, size));
    CHECK(size == payload.size() && std::equal(payload.begin(), payload.end(), data));
    for (const std::size_t at : {std::size_t{0}, std::size_t{4}, std::size_t{8}, std::size_t{12},
                                 file.size() - 1}) {
        std::vector<std::uint8_t> bad = file;

        bad[at] ^= 0x01;
        CHECK(!qnes::unframe_state(bad, data, size));
    }
    std::vector<std::uint8_t> longer = file;

    longer.push_back(0);
    CHECK(!qnes::unframe_state(longer, data, size));
    file.pop_back();
    CHECK(!qnes::unframe_state(file, data, size));
    file.resize(10);
    CHECK(!qnes::unframe_state(file, data, size));
    return true;
}

/* Writes of register and value, run as a program: the backdrop red, rendering on, NMI on with a
 * handler that does an OAM DMA, all five channels (the DMC fed from PRG) and a loop that counts in
 * RAM. */
std::unique_ptr<qnes::Nrom> busy_board(std::uint8_t pulse_period = 0xFD) {
    const std::uint16_t writes[][2] = {
        {0x2006, 0x3F}, {0x2006, 0x00}, {0x2007, 0x16}, {0x2001, 0x1E}, {0x2000, 0x80},
        {0x4000, 0xBF}, {0x4002, pulse_period}, {0x4003, 0x08}, {0x4008, 0xFF}, {0x400A, 0x40},
        {0x400B, 0x08}, {0x400C, 0x1F}, {0x400E, 0x05}, {0x400F, 0x08}, {0x4010, 0x4F},
        {0x4012, 0x00}, {0x4013, 0x10}, {0x4015, 0x1F},
    };
    std::vector<std::uint8_t> program;

    for (const auto& write : writes) {
        program.insert(program.end(), {0xA9, static_cast<std::uint8_t>(write[1]), 0x8D,
                                       static_cast<std::uint8_t>(write[0] & 0xFF),
                                       static_cast<std::uint8_t>(write[0] >> 8)});
    }
    const auto loop = static_cast<std::uint16_t>(0x8000 + program.size());

    program.insert(program.end(), {0xE6, 0x00, 0xE6, 0x01, 0x4C, static_cast<std::uint8_t>(loop),
                                   static_cast<std::uint8_t>(loop >> 8)});
    return board(program, {0xE6, 0x02, 0xA9, 0x02, 0x8D, 0x14, 0x40, 0x40});
}

/* FNV-1a over what a run is made of, so two runs can be told apart without keeping them. */
struct Digest {
    std::uint64_t hash = 14695981039346656037ULL;

    void add(std::uint64_t value) {
        for (unsigned i = 0; i < 8; ++i) {
            hash = (hash ^ ((value >> (8 * i)) & 0xFF)) * 1099511628211ULL;
        }
    }
};

/* Runs frames and digests the CPU, the picture, the RAM and, if asked, the sound. */
std::uint64_t run_and_digest(Console& console, unsigned frames, bool with_audio) {
    Digest digest;
    std::vector<std::uint32_t> pixels(qnes::Ppu::frame_width * qnes::Ppu::frame_height);

    for (unsigned i = 0; i < frames; ++i) {
        console.run_frame();
        console.ppu().copy_rgb(pixels.data());
        for (const std::uint32_t pixel : pixels) {
            digest.add(pixel);
        }
        const auto regs = console.cpu().registers();

        digest.add(regs.pc);
        digest.add(regs.a);
        digest.add(regs.x);
        digest.add(regs.y);
        digest.add(regs.sp);
        digest.add(regs.p);
        digest.add(console.cpu_cycles());
        digest.add(console.ppu().dots());
        for (std::uint16_t address = 0; address < 0x800; ++address) {
            digest.add(console.bus().peek(address));
        }
        const qnes::Apu& apu = console.bus().apu();

        for (unsigned n = 0; n < 2; ++n) {
            digest.add(apu.pulse(n).output());
            digest.add(apu.pulse(n).length_counter());
            digest.add(apu.pulse(n).envelope_decay());
        }
        digest.add(apu.triangle().output());
        digest.add(apu.triangle().linear_counter());
        digest.add(apu.noise().output());
        digest.add(apu.noise().shift_register());
        digest.add(apu.dmc().output());
        digest.add(apu.dmc().bytes_remaining());
        digest.add(apu.frame_cycle());
        digest.add(apu.irq_asserted());
        digest.add(console.bus().data_bus());
        if (with_audio) {
            for (const float sample : console.bus().apu().take_samples()) {
                std::uint32_t bits = 0;

                std::memcpy(&bits, &sample, sizeof bits);
                digest.add(bits);
            }
        }
    }
    return digest.hash;
}

/* The next n cycles' bus traffic of two consoles, the CPU's held cycles among it: what shows a
 * timing that is a cycle out where the end of a frame does not. */
bool same_next_cycles(Console& a, Console& b, unsigned n) {
    for (unsigned i = 0; i < n; ++i) {
        const auto x = a.tick();
        const auto y = b.tick();

        if (x.cycle.addr != y.cycle.addr || x.cycle.data != y.cycle.data ||
            x.cycle.rw != y.cycle.rw || x.cycle.held != y.cycle.held ||
            x.cycle.sync != y.cycle.sync) {
            return false;
        }
    }
    return true;
}

/* A console of the same board that has been run somewhere else, to load a state into: a field a
 * load forgets then keeps a value of its own and not the power-on one. */
std::unique_ptr<Console> elsewhere() {
    auto console = std::make_unique<Console>(busy_board());

    for (unsigned i = 0; i < 10; ++i) {
        console->run_frame();
    }
    console->ppu().write_register(6, 0x3F);  // another backdrop colour than the program's
    console->ppu().write_register(6, 0x00);
    console->ppu().write_register(7, 0x2A);
    console->run_frame();
    for (unsigned i = 0; i < 777; ++i) {
        (void)console->tick();
    }
    return console;
}

void tick_until_held(Console& console) {
    for (unsigned guard = 0; guard < 1000000 && !console.cpu().snapshot().rdy_held; ++guard) {
        (void)console.tick();
    }
}

/* The point of a save state: what runs after a load is what would have run after the save. */
TEST(a_loaded_state_runs_exactly_as_the_saved_console_did) {
    Console first(busy_board());

    for (unsigned i = 0; i < 7; ++i) {
        first.run_frame();
    }
    for (unsigned i = 0; i < 14000; ++i) {  // down the picture, with the top lines drawn
        (void)first.tick();
    }
    CHECK(first.ppu().scanline() > 60 && first.ppu().scanline() < qnes::Ppu::frame_height);
    const std::vector<std::uint8_t> saved = first.save_state();
    const std::uint64_t expected = run_and_digest(first, 3, false);
    auto second = elsewhere();

    CHECK(second->load_state(saved));
    CHECK(run_and_digest(*second, 3, false) == expected);
    CHECK(first.load_state(saved));  // back to the save, in the console that left it
    CHECK(run_and_digest(first, 3, false) == expected);
    return true;
}

/* The write-ignore window is part of the state: one saved inside it ends where it would have. */
TEST(a_state_saved_in_the_write_ignore_window_keeps_it) {
    Console first(busy_board());

    first.run_frame();
    const unsigned left = first.ppu().write_ignore_dots();

    CHECK(left > 0);
    const std::vector<std::uint8_t> saved = first.save_state();
    auto second = elsewhere();

    CHECK(second->ppu().write_ignore_dots() == 0);
    CHECK(second->load_state(saved));
    CHECK(second->ppu().write_ignore_dots() == left);
    return true;
}

/* The same, saved while an OAM DMA or the DMC's holds the CPU. */
TEST(a_state_saved_during_dma_resumes_exactly) {
    Console first(busy_board());

    first.ppu().end_write_ignore();  // the program writes $4015 and the PPU's registers at once
    for (unsigned i = 0; i < 3; ++i) {
        first.run_frame();
    }
    tick_until_held(first);
    CHECK(first.cpu().snapshot().rdy_held);
    for (unsigned i = 0; i < 100; ++i) {  // an OAM DMA is still going after 100 cycles
        (void)first.tick();
    }
    CHECK(first.cpu().snapshot().rdy_held);
    const std::vector<std::uint8_t> saved = first.save_state();
    auto second = elsewhere();

    CHECK(second->load_state(saved));
    CHECK(same_next_cycles(first, *second, 600));  // the rest of the DMA and what follows it
    CHECK(run_and_digest(first, 3, false) == run_and_digest(*second, 3, false));
    return true;
}

/* And while a DMC fetch has it: the first hold after a point well past the frame's OAM DMA. */
TEST(a_state_saved_during_a_dmc_fetch_resumes_exactly) {
    for (unsigned extra = 0; extra < 5; ++extra) {  // each cycle of the fetch in turn
        Console first(busy_board());

        for (unsigned i = 0; i < 2; ++i) {
            first.run_frame();
        }
        for (unsigned i = 0; i < 20000; ++i) {  // clear of the frame's OAM DMA
            (void)first.tick();
        }
        tick_until_held(first);
        CHECK(first.cpu().snapshot().rdy_held);
        for (unsigned i = 0; i < extra; ++i) {
            (void)first.tick();
        }
        const std::vector<std::uint8_t> saved = first.save_state();
        auto second = elsewhere();

        CHECK(second->load_state(saved));
        CHECK(same_next_cycles(first, *second, 3000));  // this fetch, and the next ones
        CHECK(run_and_digest(first, 2, false) == run_and_digest(*second, 2, false));

        /* A console at power-on has no earlier fetch whose leftovers could pass for the saved
         * one's. */
        CHECK(first.load_state(saved));
        Console fresh(busy_board());

        CHECK(fresh.load_state(saved));
        CHECK(same_next_cycles(first, fresh, 3000));
    }
    return true;
}

/* Which half of an APU cycle the next is decides when a $4017 write takes effect. */
TEST(the_apu_keeps_its_parity_through_a_load) {
    const std::vector<std::uint8_t> idle = {0x4C, 0x00, 0x80};

    for (unsigned parity = 0; parity < 2; ++parity) {
        Console first(board(idle));
        Console second(board(idle));

        for (unsigned i = 0; i < 4000 + parity; ++i) {
            (void)first.tick();
        }
        for (unsigned i = 0; i < 3000; ++i) {
            (void)second.tick();
        }
        const std::vector<std::uint8_t> saved = first.save_state();

        CHECK(second.load_state(saved));
        first.bus().write(0x4017, 0x80, qnes::Access::data);
        second.bus().write(0x4017, 0x80, qnes::Access::data);
        for (unsigned i = 0; i < 6; ++i) {
            (void)first.tick();
            (void)second.tick();
            CHECK(first.bus().apu().frame_cycle() == second.bus().apu().frame_cycle());
        }
    }
    return true;
}

/* The console gives the CPU's NMI line only when the PPU's pin changes, so a load must not trust
 * the level it has remembered: a file whose CPU level and pin disagree is put right at the next dot. */
TEST(the_next_dot_after_a_load_puts_the_cpus_nmi_line_where_the_pin_is) {
    const std::vector<std::uint8_t> idle = {0x4C, 0x00, 0x80};
    Console first(board(idle));
    Console second(board(idle));

    for (unsigned i = 0; i < 100; ++i) {
        (void)first.tick();
    }
    CHECK(!first.ppu().nmi_line());
    first.cpu().set_nmi(true);  // the CPU's line up with the PPU's pin down
    CHECK(first.cpu().snapshot().nmi);
    CHECK(second.load_state(first.save_state()));
    CHECK(second.cpu().snapshot().nmi);
    (void)second.tick();
    CHECK(!second.cpu().snapshot().nmi);
    return true;
}

TEST(sound_after_a_load_is_the_same_each_time_and_the_rate_is_kept) {
    Console first(busy_board());

    first.bus().apu().set_sample_rate(48000);
    for (unsigned i = 0; i < 5; ++i) {
        first.run_frame();
    }
    const std::vector<std::uint8_t> saved = first.save_state();

    CHECK(first.load_state(saved));
    const std::uint64_t one = run_and_digest(first, 3, true);

    CHECK(first.load_state(saved));
    CHECK(run_and_digest(first, 3, true) == one);
    first.run_frame();
    CHECK(first.bus().apu().take_samples().size() > 700);  // still sampling, at 48 kHz
    return true;
}

TEST(a_state_saved_twice_in_a_row_is_the_same_bytes) {
    Console console(busy_board());

    for (unsigned i = 0; i < 4; ++i) {
        console.run_frame();
    }
    CHECK(console.save_state() == console.save_state());
    return true;
}

/* What a load leaves behind when it is refused: the console as it was. */
TEST(a_refused_state_leaves_the_console_as_it_was) {
    Console console(busy_board());

    for (unsigned i = 0; i < 4; ++i) {
        console.run_frame();
    }
    const std::vector<std::uint8_t> before = console.save_state();
    std::vector<std::uint8_t> bad;

    CHECK(!console.load_state({}));
    CHECK(console.save_state() == before);
    bad = before;
    bad[0] = 'X';
    CHECK(!console.load_state(bad));
    bad = before;
    bad[4] = 99;  // another version
    CHECK(!console.load_state(bad));
    bad = before;
    bad.pop_back();
    CHECK(!console.load_state(bad));
    bad = before;
    bad.push_back(0);
    CHECK(!console.load_state(bad));
    bad = before;
    bad[bad.size() / 2] ^= 0x10;  // the CRC sees it
    CHECK(!console.load_state(bad));
    CHECK(console.save_state() == before);
    return true;
}

/* A state of a PAL console is not an NTSC one's: the clock ratio and the tables differ, so the file
 * records the region and a console of the other refuses it, leaving itself as it was. */
TEST(a_state_of_another_region_is_refused_and_undone) {
    Console ntsc(board({0xEA}));
    Console pal(board({0xEA}), qnes::Region::pal);

    for (int i = 0; i < 100; ++i) {
        (void)ntsc.tick();
        (void)pal.tick();
    }
    const auto ntsc_state = ntsc.save_state();
    const auto pal_state = pal.save_state();
    const auto before = ntsc.save_state();

    CHECK(!ntsc.load_state(pal_state));
    CHECK(ntsc.save_state() == before);
    CHECK(!pal.load_state(ntsc_state));
    CHECK(pal.load_state(pal_state));
    CHECK(ntsc.load_state(ntsc_state));
    return true;
}

/* A state of another cartridge passes the header and the CRC, is read into the CPU, the PPU and
 * the rest, and is refused at the board: the console must be put back. */
TEST(a_state_of_another_cartridge_is_refused_and_undone) {
    Console other(busy_board(0x80));  // PRG differs from the other console's in one byte
    Console console(busy_board());

    for (unsigned i = 0; i < 7; ++i) {
        other.run_frame();
    }
    for (unsigned i = 0; i < 3; ++i) {
        console.run_frame();
    }
    const std::vector<std::uint8_t> foreign = other.save_state();
    const std::vector<std::uint8_t> before = console.save_state();

    CHECK(foreign != before);
    CHECK(!console.load_state(foreign));
    CHECK(console.save_state() == before);
    return true;
}

/* A board's registers and RAM and what they select. */
std::uint64_t fingerprint(Mapper& mapper) {
    Digest digest;

    for (std::uint32_t address = 0x6000; address < 0x10000; ++address) {
        const auto byte = mapper.cpu_read(static_cast<std::uint16_t>(address));

        digest.add(byte ? *byte : 0x100);
    }
    for (std::uint16_t address = 0; address < 0x2000; ++address) {
        digest.add(mapper.ppu_read(address));
    }
    digest.add(static_cast<std::uint64_t>(mapper.mirroring()));
    /* The MMC3's counter shows only by clocking it, with rises of A12 far enough apart. This
     * changes the board, so it is done from the same state each time. */
    for (std::uint64_t dot = 1; dot < 1000; dot += 40) {
        mapper.ppu_address(0x0000, dot);
        mapper.ppu_address(0x1000, dot + 20);
        digest.add(mapper.irq_asserted());
    }
    return digest.hash;
}

Cartridge cartridge(std::uint8_t mapper, std::size_t prg_banks_16k, std::size_t chr_banks_8k) {
    Cartridge cart;

    cart.mapper = mapper;
    cart.mirroring = qnes::Mirroring::vertical;
    for (std::size_t i = 0; i < prg_banks_16k * 16384; ++i) {
        cart.prg.push_back(static_cast<std::uint8_t>((i >> 14) * 7 + (i & 0xFF) + (i >> 8)));
    }
    cart.chr_ram = chr_banks_8k == 0;
    for (std::size_t i = 0; i < chr_banks_8k * 8192; ++i) {
        cart.chr.push_back(static_cast<std::uint8_t>((i >> 13) * 11 + (i & 0x7F) + (i >> 10)));
    }
    return cart;
}

/* One register write, with cycles after it for the boards that watch the CPU's writes. */
void poke(Mapper& mapper, std::uint16_t address, std::uint8_t value) {
    mapper.cpu_write(address, value);
    mapper.cpu_cycle();
    mapper.cpu_cycle();
}

/* MMC1's registers take their value a bit at a time. */
void serial(Mapper& mapper, std::uint16_t address, std::uint8_t value) {
    for (unsigned bit = 0; bit < 5; ++bit) {
        poke(mapper, address, (value >> bit) & 1);
    }
}

/* Puts the registers into one of two states, selected by which, and writes the RAM. */
void configure(Mapper& mapper, std::uint8_t number, unsigned which) {
    const auto v = static_cast<std::uint8_t>(which == 0 ? 1 : 2);

    poke(mapper, 0x6000, static_cast<std::uint8_t>(0x10 * v));  // PRG RAM, where there is any
    mapper.ppu_write(0x0123, static_cast<std::uint8_t>(0x50 + v));  // CHR RAM, where there is any
    switch (number) {
    case 1:
        serial(mapper, 0x8000, which == 0 ? 0x0E : 0x1B);
        serial(mapper, 0xA000, v);
        serial(mapper, 0xC000, static_cast<std::uint8_t>(v + 2));
        serial(mapper, 0xE000, v);
        if (which == 0) {  // four bits of the next register, the last write just made
            poke(mapper, 0x8000, 1);
            poke(mapper, 0x8000, 1);
            poke(mapper, 0x8000, 1);
            mapper.cpu_write(0x8000, 1);
        }
        break;
    case 2:
    case 3:
        poke(mapper, 0x8000, v);
        break;
    case 4:
        poke(mapper, 0x8000, 6);
        poke(mapper, 0x8001, v);
        poke(mapper, 0x8000, 0);
        poke(mapper, 0x8001, static_cast<std::uint8_t>(v * 2));
        poke(mapper, 0xA000, static_cast<std::uint8_t>(which));
        poke(mapper, 0xC000, static_cast<std::uint8_t>(20 + v));
        poke(mapper, 0xC001, 0);
        poke(mapper, 0xE001, 0);
        mapper.ppu_address(0x1000, 10);                  // A12 high, then
        mapper.ppu_address(0x0000, 100 + 50 * which);    // low since then
        break;
    case 7:
        poke(mapper, 0x8000, which == 0 ? 0x01 : 0x12);
        break;
    case 66:
        poke(mapper, 0x8000, which == 0 ? 0x21 : 0x12);
        break;
    case 11:
        poke(mapper, 0x8000, which == 0 ? 0x31 : 0x22);
        break;
    case 34:
        poke(mapper, 0x8000, which == 0 ? 1 : 2);
        break;
    case 71:
        poke(mapper, 0xC000, which == 0 ? 1 : 5);
        break;
    case 79:
        poke(mapper, 0x4100, which == 0 ? 0x0B : 0x02);
        break;
    case 140:
        poke(mapper, 0x6000, which == 0 ? 0x13 : 0x25);
        break;
    case 180:  // bus conflicts: $80FF holds $FF in the fixed first bank
        poke(mapper, 0x80FF, which == 0 ? 3 : 5);
        break;
    case 148:  // bus conflicts: $80FF holds $FF in the first bank and $8D in the second
        poke(mapper, 0x80FF, which == 0 ? 0x0B : 0x14);
        break;
    default:
        break;
    }
}

/* What happens next, which shows the state a register value cannot: MMC1's half-made register and
 * its refusal of a write one cycle after another, MMC3's filter on A12. */
void carry_on(Mapper& mapper, std::uint8_t number) {
    if (number == 1) {
        mapper.cpu_cycle();
        mapper.cpu_write(0x8000, 0);  // the cycle after the last write: ignored
        mapper.cpu_cycle();
        mapper.cpu_cycle();
        mapper.cpu_write(0x8000, 1);  // the fifth bit, which loads the control register
        mapper.cpu_cycle();
    } else if (number == 4) {
        mapper.ppu_address(0x1000, 103);  // too soon after the fall (at 100): not a clock
    }
}

TEST(every_board_gives_back_its_registers_and_ram) {
    struct Board {
        std::uint8_t number;
        std::size_t prg;
        std::size_t chr;
    };
    const Board boards[] = {{0, 2, 0}, {1, 8, 4}, {2, 8, 0}, {3, 2, 4},
                            {4, 8, 8}, {7, 8, 0}, {11, 8, 4}, {34, 8, 0}, {66, 8, 4}, {71, 8, 0},
                            {79, 8, 4}, {140, 8, 4}, {148, 8, 4}, {180, 8, 0}};

    for (const Board& board_case : boards) {
        auto made = qnes::make_mapper(cartridge(board_case.number, board_case.prg, board_case.chr));

        CHECK(made != nullptr);
        Mapper& mapper = *made;
        Console console(std::move(made));

        configure(mapper, board_case.number, 0);
        const std::vector<std::uint8_t> saved = console.save_state();

        carry_on(mapper, board_case.number);
        const std::uint64_t saved_print = fingerprint(mapper);

        CHECK(console.load_state(saved));  // back before the carrying on and the clocks
        configure(mapper, board_case.number, 1);
        carry_on(mapper, board_case.number);
        CHECK(fingerprint(mapper) != saved_print);  // the second state is a different one
        CHECK(console.load_state(saved));
        CHECK(console.save_state() == saved);
        carry_on(mapper, board_case.number);
        CHECK(fingerprint(mapper) == saved_print);
    }
    return true;
}

/* MMC1's registers are five bits, its shift register is a marker bit and the bits so far, and the
 * cycle of its last write cannot lie after now: a state that says otherwise is refused. The fields
 * are the last 37 bytes of the board's state (see Mmc1::board_state). */
TEST(mmc1_refuses_register_values_it_cannot_hold) {
    const auto made = [] { return qnes::make_mapper(cartridge(1, 2, 1)); };
    auto fresh = made();
    const std::vector<std::uint8_t> good = saved_bytes(*fresh);
    const std::size_t end = good.size();
    const std::size_t shift_at = end - 21, control_at = end - 20, chr0_at = end - 19,
                      chr1_at = end - 18, prg_at = end - 17, last_write_at = end - 8;

    const auto loads_mmc1 = [&](const std::vector<std::uint8_t>& bytes) {
        auto m = made();
        StateIo in(bytes.data(), bytes.size());

        m->state(in);
        return in.done();
    };
    CHECK(loads_mmc1(good));

    const auto with = [&](std::size_t at, std::uint8_t value) {
        std::vector<std::uint8_t> bytes = good;

        bytes[at] = value;
        return loads_mmc1(bytes);
    };
    CHECK(with(shift_at, 0x1F) && !with(shift_at, 0) && !with(shift_at, 0x20));
    for (const std::size_t at : {control_at, chr0_at, chr1_at, prg_at}) {
        CHECK(with(at, 0x1F) && !with(at, 0x20) && !with(at, 0xFF));
    }
    /* No write yet is all ones; a write at cycle 0 is 1, and 2 is a cycle that has not come. */
    std::vector<std::uint8_t> written = good;

    std::fill(written.begin() + static_cast<std::ptrdiff_t>(last_write_at), written.end(), 0);
    written[last_write_at] = 1;
    CHECK(loads_mmc1(written));
    written[last_write_at] = 2;
    CHECK(!loads_mmc1(written));
    return true;
}

/* The 2 KB of CHR RAM of mappers 74 and 191 is in the state too. */
TEST(the_clones_chr_ram_comes_back) {
    for (const std::uint8_t number : {std::uint8_t{74}, std::uint8_t{191}}) {
        auto made = qnes::make_mapper(cartridge(number, 8, 16));

        CHECK(made != nullptr);
        Mapper& mapper = *made;
        Console console(std::move(made));
        const std::uint8_t bank = number == 74 ? 8 : 0x80;

        poke(mapper, 0x8000, 2);  // R2 is at $1000
        poke(mapper, 0x8001, bank);
        mapper.ppu_write(0x1010, 0x6B);
        const std::vector<std::uint8_t> saved = console.save_state();

        mapper.ppu_write(0x1010, 0x00);
        CHECK(mapper.ppu_read(0x1010) == 0);
        CHECK(console.load_state(saved));
        CHECK(mapper.ppu_read(0x1010) == 0x6B);
    }
    return true;
}

/* The PRG RAM that Mmc1 has is in the state too. */
TEST(the_prg_ram_comes_back) {
    auto made = qnes::make_mapper(cartridge(1, 2, 1));
    Mapper& mapper = *made;
    Console console(std::move(made));

    console.bus().write(0x6123, 0x77, qnes::Access::data);
    const std::vector<std::uint8_t> saved = console.save_state();

    console.bus().write(0x6123, 0x99, qnes::Access::data);
    CHECK(mapper.cpu_read(0x6123) == std::optional<std::uint8_t>(0x99));
    CHECK(console.load_state(saved));
    CHECK(mapper.cpu_read(0x6123) == std::optional<std::uint8_t>(0x77));
    return true;
}

/* The latch's bits keep the dot each was last set at, so that they decay on time after a load. */
TEST(the_ppu_latch_decays_on_schedule_after_a_load) {
    const std::vector<std::uint8_t> idle = {0x4C, 0x00, 0x80};  // no OAM DMA to load the latch
    Console first(board(idle));
    const std::uint64_t long_leg = qnes::Ppu::io_decay_dots * 6 / 10 / 3;  // in CPU cycles
    const std::uint64_t short_leg = qnes::Ppu::io_decay_dots / 2 / 3;

    first.ppu().write_register(2, 0xFF);
    for (std::uint64_t i = 0; i < long_leg; ++i) {
        (void)first.tick();
    }
    first.ppu().write_register(2, 0xFF);  // set again, over half a life ago
    for (std::uint64_t i = 0; i < short_leg; ++i) {
        (void)first.tick();
    }
    const std::vector<std::uint8_t> saved = first.save_state();
    Console second(board(idle));

    for (unsigned i = 0; i < 5000; ++i) {
        (void)second.tick();
    }
    CHECK(second.load_state(saved));
    CHECK(first.ppu().read_register(0) == 0xFF);  // half a life since the second write
    CHECK(second.ppu().read_register(0) == 0xFF);
    return true;
}

/* The data bus and a controller's shift register, which the CPU's program does not reach. */
TEST(the_data_bus_and_the_controllers_come_back) {
    Console first(busy_board());

    first.bus().controller(0).set_buttons(0xA5);
    first.bus().controller(1).set_buttons(0x3C);
    first.bus().write(0x4016, 1, qnes::Access::data);
    first.bus().write(0x4016, 0, qnes::Access::data);
    for (unsigned i = 0; i < 3; ++i) {
        (void)first.bus().read(0x4016, qnes::Access::data);
    }
    first.bus().write(0x0300, 0xC7, qnes::Access::data);
    const std::vector<std::uint8_t> saved = first.save_state();
    auto second = elsewhere();

    second->bus().controller(0).set_buttons(0xA5);
    second->bus().controller(1).set_buttons(0x3C);
    CHECK(second->load_state(saved));
    CHECK(second->bus().data_bus() == 0xC7);
    for (unsigned i = 0; i < 12; ++i) {  // the rest of controller 1, then the 1s behind it
        CHECK((first.bus().read(0x4016, qnes::Access::data) & 1) ==
              (second->bus().read(0x4016, qnes::Access::data) & 1));
    }
    first.bus().write(0x4016, 1, qnes::Access::data);  // the strobe high: every read is A
    const std::vector<std::uint8_t> strobing = first.save_state();

    CHECK(second->load_state(strobing));
    for (unsigned i = 0; i < 4; ++i) {
        CHECK((first.bus().read(0x4016, qnes::Access::data) & 1) ==
              (second->bus().read(0x4016, qnes::Access::data) & 1));
    }
    return true;
}

/* An IRQ raised in the last cycle is on its way to the CPU: one cycle later it arrives. */
TEST(an_irq_in_flight_when_saved_arrives_on_time) {
    /* CLI, then a loop; the handler counts and returns; the frame counter's IRQ is on. */
    const std::vector<std::uint8_t> main_program = {0x58, 0xE6, 0x00, 0x4C, 0x01, 0x80};
    const std::vector<std::uint8_t> handler = {0xE6, 0x01, 0xAD, 0x15, 0x40, 0x40};
    Console first(board(main_program, {}, handler));

    CHECK(!first.bus().apu().irq_asserted());
    for (unsigned guard = 0; guard < 100000 && !first.bus().apu().irq_asserted(); ++guard) {
        (void)first.tick();
    }
    CHECK(first.bus().apu().irq_asserted());
    const std::vector<std::uint8_t> saved = first.save_state();
    Console second(board(main_program, {}, handler));

    for (unsigned i = 0; i < 4321; ++i) {
        (void)second.tick();
    }
    CHECK(second.load_state(saved));
    CHECK(same_next_cycles(first, second, 40));
    CHECK(first.bus().peek(0x0001) == second.bus().peek(0x0001));
    return true;
}

/* A state of one board is not another's even when the numbers of banks fit. */
TEST(a_state_of_another_board_is_refused) {
    auto a = qnes::make_mapper(cartridge(2, 8, 0));
    auto b = qnes::make_mapper(cartridge(7, 8, 0));
    Console uxrom(std::move(a));
    Console axrom(std::move(b));
    const std::vector<std::uint8_t> saved = uxrom.save_state();
    const std::vector<std::uint8_t> before = axrom.save_state();

    CHECK(!axrom.load_state(saved));
    CHECK(axrom.save_state() == before);
    return true;
}

}  // namespace
