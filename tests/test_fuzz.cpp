/*
 * Seeded fuzzing of what reads the user's files: the iNES parser, the boards a parsed image makes,
 * and the state loader. The seed is fixed, so a failure repeats; the counts are small enough for
 * every run, and the environment multiplies them for a deep one:
 *
 *     QNES_FUZZ_SCALE=20 QNES_FUZZ_SEED=7 ./qnes_tests
 *
 * The point of the tests is that nothing may crash or be undefined (so run them in the sanitizer
 * build) and that a refused state changes nothing. The state's CRC would stop random damage at the
 * door, so the loader's own checks are reached by signing the damaged payload again.
 */
#include <console.h>
#include <ines.h>
#include <mapper.h>
#include <ppu.h>
#include <state.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

#include "test_common.h"

namespace {

using qnes::Cartridge;
using qnes::Console;
using qnes::InesError;
using qnes::Mapper;
using qnes::StateIo;

class Rng {
public:
    explicit Rng(std::uint64_t seed) : state_(seed * 0x9E3779B97F4A7C15ULL + 1) {}

    std::uint64_t next() {
        state_ ^= state_ >> 12;
        state_ ^= state_ << 25;
        state_ ^= state_ >> 27;
        return state_ * 0x2545F4914F6CDD1DULL;
    }
    unsigned below(unsigned n) { return static_cast<unsigned>(next() >> 33) % n; }
    std::uint8_t byte() { return static_cast<std::uint8_t>(next() >> 56); }

private:
    std::uint64_t state_;
};

unsigned env_number(const char* name, unsigned fallback) {
#ifdef _MSC_VER
#pragma warning(suppress : 4996)  // getenv: there is no thread here to race it
#endif
    const char* text = std::getenv(name);

    return text != nullptr && *text != '\0' ? static_cast<unsigned>(std::strtoul(text, nullptr, 10))
                                            : fallback;
}

unsigned iterations(unsigned base) {
    return base * env_number("QNES_FUZZ_SCALE", 1);
}

std::uint64_t seed() {
    return env_number("QNES_FUZZ_SEED", 1);
}

/* What a failing check says about where it was, so the run can be repeated. */
char context[160];

#define FUZZ_CHECK(expression)                                                                \
    do {                                                                                      \
        if (!(expression)) {                                                                  \
            std::fprintf(stderr, "%s:%d: %s\n  at %s (QNES_FUZZ_SEED=%llu)\n", __FILE__,      \
                         __LINE__, #expression, context,                                      \
                         static_cast<unsigned long long>(seed()));                            \
            return false;                                                                     \
        }                                                                                     \
    } while (0)

/* ---- the iNES parser ---- */

bool is_nes2(const std::vector<std::uint8_t>& d) {
    return (d[7] & 0x0C) == 0x08;
}

/* A ROM area's size in bytes, worked out the long way: NES 2.0's $F form is 2^E * (2M + 1). */
std::uint64_t rom_bytes(const std::vector<std::uint8_t>& d, unsigned low_index, bool chr) {
    const std::uint64_t unit = chr ? 8192 : 16384;
    const unsigned low = d[low_index];

    if (!is_nes2(d)) {
        return low * unit;
    }
    const unsigned msb = chr ? d[9] >> 4 : d[9] & 0x0FU;
    if (msb != 0x0F) {
        return (msb * 256ULL + low) * unit;
    }
    std::uint64_t size = (low & 3U) * 2 + 1;

    for (unsigned e = low >> 2; e > 0; --e) {
        size = std::min<std::uint64_t>(size * 2, std::uint64_t{1} << 50);  // past any file
    }
    return size;
}

std::uint64_t file_need(const std::vector<std::uint8_t>& d) {
    return 16 + ((d[6] & 4) != 0 ? 512 : 0) + rom_bytes(d, 4, false) + rom_bytes(d, 5, true);
}

InesError expected_error(const std::vector<std::uint8_t>& d) {
    if (d.size() < 16) {
        return InesError::too_short;
    }
    if (d[0] != 'N' || d[1] != 'E' || d[2] != 'S' || d[3] != 0x1A) {
        return InesError::magic;
    }
    if (rom_bytes(d, 4, false) == 0) {
        return InesError::no_prg;
    }
    return d.size() < file_need(d) ? InesError::truncated : InesError::ok;
}

/* A header with random flags, and a body of random bytes of a length around what it asks for. */
std::vector<std::uint8_t> random_image(Rng& rng) {
    std::vector<std::uint8_t> d;

    switch (rng.below(4)) {
    case 0:  // anything at all, short
        d.resize(rng.below(40));
        for (auto& b : d) {
            b = rng.byte();
        }
        return d;
    case 1:  // the magic and a random header, and a short body
        d = {'N', 'E', 'S', 0x1A};
        for (unsigned i = 4; i < 16; ++i) {
            d.push_back(rng.byte());
        }
        d.resize(16 + rng.below(100000));
        for (std::size_t i = 16; i < d.size(); ++i) {
            d[i] = rng.byte();
        }
        return d;
    default:  // a header whose body is exactly, or one byte off from, what it asks for
        const bool nes2 = rng.below(3) == 0;
        d = {'N', 'E', 'S', 0x1A, static_cast<std::uint8_t>(1 + rng.below(40)),
             static_cast<std::uint8_t>(rng.below(40)), rng.byte(),
             static_cast<std::uint8_t>((rng.byte() & 0xF3U) | (nes2 ? 0x08U : 0U))};
        for (unsigned i = 8; i < 16; ++i) {
            d.push_back(rng.below(4) == 0 ? rng.byte() : std::uint8_t{0});
        }
        if (nes2) {  // sizes in units, or in the $F form with an exponent small enough to build
            const bool exp_prg = rng.below(4) == 0, exp_chr = rng.below(4) == 0;

            d[9] = static_cast<std::uint8_t>((exp_chr ? 0xF0U : rng.below(2) << 4) |
                                             (exp_prg ? 0x0FU : rng.below(2)));
            d[4] = exp_prg ? static_cast<std::uint8_t>((rng.below(15) << 2) | rng.below(4)) : d[4];
            d[5] = exp_chr ? static_cast<std::uint8_t>((rng.below(15) << 2) | rng.below(4)) : d[5];
        }
        std::size_t need = static_cast<std::size_t>(file_need(d));

        need += rng.below(3) == 0 ? static_cast<std::size_t>(rng.below(3)) - 1 : 0;
        d.resize(need);
        for (std::size_t i = 16; i < d.size(); ++i) {
            d[i] = rng.byte();
        }
        return d;
    }
}

TEST(the_ines_parser_agrees_with_an_oracle_on_random_files) {
    Rng rng(seed());
    const unsigned count = iterations(1000);

    for (unsigned i = 0; i < count; ++i) {
        const std::vector<std::uint8_t> d = random_image(rng);
        Cartridge cart;
        Cartridge sentinel;

        std::snprintf(context, sizeof context, "ines file %u (%zu bytes)", i, d.size());
        cart.mapper = 77;
        cart.prg.assign(3, 0xAB);
        sentinel = cart;
        const InesError error = qnes::parse_ines(d, cart);

        FUZZ_CHECK(error == expected_error(d));
        if (error != InesError::ok) {
            FUZZ_CHECK(cart.mapper == 77 && cart.prg == sentinel.prg);  // left as it was
            continue;
        }
        const bool clean = (d[12] | d[13] | d[14] | d[15]) == 0;

        FUZZ_CHECK(cart.prg.size() == rom_bytes(d, 4, false) &&
                   cart.chr.size() == rom_bytes(d, 5, true));
        FUZZ_CHECK(cart.chr_ram == cart.chr.empty());
        FUZZ_CHECK(cart.trainer.size() == ((d[6] & 4) != 0 ? 512U : 0U));
        if (is_nes2(d)) {
            FUZZ_CHECK(cart.mapper == ((d[6] >> 4) | (d[7] & 0xF0) | ((d[8] & 0x0F) << 8)));
            FUZZ_CHECK(cart.submapper == d[8] >> 4);
            const auto ram = [](unsigned n) { return n == 0 ? 0U : 64U << n; };
            FUZZ_CHECK(cart.prg_ram_size == ram(d[10] & 15U) && cart.prg_nvram_size == ram(d[10] >> 4));
            FUZZ_CHECK(cart.chr_ram_size == ram(d[11] & 15U) && cart.chr_nvram_size == ram(d[11] >> 4));
        } else {
            FUZZ_CHECK(cart.mapper == ((d[6] >> 4) | (clean ? d[7] & 0xF0 : 0)));
            FUZZ_CHECK(cart.submapper == 0);
            FUZZ_CHECK(cart.prg_ram_size == 0 && cart.prg_nvram_size == 0);
            FUZZ_CHECK(cart.chr_ram_size == 0 && cart.chr_nvram_size == 0);
        }
        FUZZ_CHECK(cart.battery == ((d[6] & 2) != 0));
        const auto prg_at = d.begin() + 16 + static_cast<std::ptrdiff_t>(cart.trainer.size());

        FUZZ_CHECK(std::equal(cart.prg.begin(), cart.prg.end(), prg_at));
        FUZZ_CHECK(std::equal(cart.chr.begin(), cart.chr.end(),
                              prg_at + static_cast<std::ptrdiff_t>(cart.prg.size())));
    }
    return true;
}

/* ---- the boards ---- */

TEST(a_board_made_from_a_random_image_survives_random_accesses) {
    Rng rng(seed() + 100);
    const unsigned count = iterations(60);
    const unsigned boards[] = {0, 1, 2, 3, 4, 7, 66, 5, 9, 200};  // the last three have no board
    const unsigned prg_sizes[] = {1, 2, 3, 4, 7, 8, 16, 32, 33, 64};
    const unsigned chr_sizes[] = {0, 1, 2, 3, 4, 8, 16, 32, 33};
    unsigned made = 0;

    for (unsigned i = 0; i < count; ++i) {
        const unsigned mapper = boards[rng.below(10)];
        const unsigned prg_banks = prg_sizes[rng.below(10)];
        const unsigned chr_banks = chr_sizes[rng.below(9)];
        const auto flags6 = static_cast<std::uint8_t>(((mapper & 15) << 4) | rng.below(16));
        std::vector<std::uint8_t> image = {'N', 'E', 'S', 0x1A, static_cast<std::uint8_t>(prg_banks),
                                           static_cast<std::uint8_t>(chr_banks), flags6,
                                           static_cast<std::uint8_t>(mapper & 0xF0),
                                           0, 0, 0, 0, 0, 0, 0, 0};
        const bool trainer = (image[6] & 4) != 0;

        image.resize(16 + (trainer ? 512 : 0) + prg_banks * 16384U + chr_banks * 8192U);
        for (std::size_t k = 16; k < image.size(); ++k) {
            image[k] = rng.byte();
        }
        std::snprintf(context, sizeof context, "board image %u (mapper %u, %u PRG, %u CHR)", i,
                      mapper, prg_banks, chr_banks);
        Cartridge cart;

        FUZZ_CHECK(qnes::parse_ines(image, cart) == InesError::ok);
        const auto board = qnes::make_mapper(std::move(cart));

        if (!board) {
            continue;  // no board of that number, or none of that size
        }
        ++made;
        std::uint64_t dot = 0;

        for (unsigned op = 0; op < 3000; ++op) {
            const std::uint16_t cpu = static_cast<std::uint16_t>(0x4020 + rng.below(0xBFE0));
            const std::uint16_t ppu = static_cast<std::uint16_t>(rng.below(0x2000));

            switch (rng.below(9)) {
            case 0:
            case 1:
            case 2:
                board->cpu_write(cpu, rng.byte());
                break;
            case 3:
                (void)board->cpu_read(cpu);
                break;
            case 4:
                (void)board->ppu_read(ppu);
                break;
            case 5:
                board->ppu_write(ppu, rng.byte());
                break;
            case 6:
                dot += rng.below(40);
                board->ppu_address(static_cast<std::uint16_t>(rng.below(0x4000)), dot);
                break;
            case 7:
                board->cpu_cycle();
                (void)board->irq_asserted();
                (void)board->mirroring();
                break;
            default:
                (void)board->load_ram(board->save_ram());
                break;
            }
        }
        /* Whatever the board has come to, it saves and loads back. */
        std::vector<std::uint8_t> bytes;
        StateIo out(bytes);

        board->state(out);
        StateIo in(bytes.data(), bytes.size());

        board->state(in);
        FUZZ_CHECK(in.done());
    }
    FUZZ_CHECK(made > 0);
    return true;
}

/* ---- the state loader ---- */

/* A cartridge of random bytes that a CPU can run: the jam opcodes are NOPs and every 16 KB ends
 * with a reset vector to $8000, so each board starts at its first bank. */
Cartridge random_cartridge(Rng& rng, std::uint8_t mapper, unsigned prg_banks, unsigned chr_banks,
                           bool battery) {
    Cartridge cart;
    static const std::uint8_t jams[] = {0x02, 0x12, 0x22, 0x32, 0x42, 0x52,
                                        0x62, 0x72, 0x92, 0xB2, 0xD2, 0xF2};

    cart.mapper = mapper;
    cart.battery = battery;
    cart.mirroring = qnes::Mirroring::vertical;
    cart.chr_ram = chr_banks == 0;
    cart.prg.resize(prg_banks * 16384U);
    for (auto& b : cart.prg) {
        b = rng.byte();
        if (std::find(std::begin(jams), std::end(jams), b) != std::end(jams)) {
            b = 0xEA;
        }
    }
    for (std::size_t bank = 1; bank <= prg_banks; ++bank) {
        cart.prg[bank * 16384 - 4] = 0;  // $FFFC, $FFFD of the bank
        cart.prg[bank * 16384 - 3] = 0x80;
    }
    cart.chr.resize(chr_banks * 8192U);
    for (auto& b : cart.chr) {
        b = rng.byte();
    }
    return cart;
}

/* One or two bytes of the payload set to an extreme value: the way to a field's limit. */
std::vector<std::uint8_t> damage(std::vector<std::uint8_t> payload, std::size_t at, Rng& rng) {
    static const std::uint8_t special[] = {0x00, 0x01, 0x02, 0x7F, 0x80, 0xFE, 0xFF};
    const std::uint8_t fill = special[rng.below(7)];
    const std::size_t width = rng.below(2) + 1;

    for (std::size_t k = at; k < std::min(payload.size(), at + width); ++k) {
        payload[k] = fill;
    }
    return payload;
}

/* A bounded run, so a state that holds the CPU forever cannot hold the test. */
void run_cycles(Console& console, unsigned cycles) {
    for (unsigned i = 0; i < cycles; ++i) {
        (void)console.tick();
    }
}

TEST(a_state_with_damaged_fields_and_a_good_crc_is_refused_or_safe) {
    struct Setup {
        std::uint8_t mapper;
        unsigned prg_banks, chr_banks;
        bool battery;
    };
    const Setup setups[] = {{0, 2, 1, false}, {0, 1, 0, false}, {1, 8, 0, true},  {1, 8, 4, false},
                            {2, 8, 0, false}, {3, 2, 4, false}, {4, 16, 8, true}, {4, 8, 0, false},
                            {7, 8, 0, false}, {66, 8, 4, false}};
    const unsigned visits = iterations(20);  // the places of each payload that are damaged
    Rng rng(seed() + 200);
    unsigned refused = 0;
    unsigned accepted = 0;

    for (const Setup& setup : setups) {
        Console console(qnes::make_mapper(
            random_cartridge(rng, setup.mapper, setup.prg_banks, setup.chr_banks, setup.battery)));

        std::snprintf(context, sizeof context, "mapper %u setup", setup.mapper);
        /* The program is random bytes, which write all over the machine. */
        run_cycles(console, 2 * 29781 + rng.below(20000));
        const std::vector<std::uint8_t> pristine = console.save_state();
        const std::uint8_t* data = nullptr;
        std::size_t size = 0;

        FUZZ_CHECK(qnes::unframe_state(pristine, data, size));
        const std::vector<std::uint8_t> payload(data, data + size);

        /* The picture is the bulk of the payload and nothing checks it: leave it be. */
        std::vector<std::uint8_t> picture(qnes::Ppu::frame_width * qnes::Ppu::frame_height * 2);

        std::memcpy(picture.data(), console.ppu().frame().data(), picture.size());
        const auto found =
            std::search(payload.begin(), payload.end(), picture.begin(), picture.end());
        FUZZ_CHECK(found != payload.end());
        const std::size_t skip_begin = static_cast<std::size_t>(found - payload.begin());
        const std::size_t skip_end = skip_begin + picture.size();
        const std::size_t places = payload.size() - picture.size();
        const std::size_t stride = std::max<std::size_t>(1, places / visits);

        for (std::size_t n = rng.below(static_cast<unsigned>(stride)); n < places; n += stride) {
            const std::size_t at = n < skip_begin ? n : n + picture.size();

            std::snprintf(context, sizeof context, "mapper %u (%u PRG, %u CHR), byte %zu of %zu",
                          setup.mapper, setup.prg_banks, setup.chr_banks, at, payload.size());
            FUZZ_CHECK(at < skip_begin || at >= skip_end);
            FUZZ_CHECK(console.load_state(pristine));
            const std::vector<std::uint8_t> file = qnes::frame_state(damage(payload, at, rng));

            if (!console.load_state(file)) {
                ++refused;
                FUZZ_CHECK(console.save_state() == pristine);  // a refusal changes nothing
                continue;
            }
            ++accepted;
            run_cycles(console, 4000);
            /* What it has come to must be a state like any other: it saves, loads back and
             * saves the same bytes. */
            const std::vector<std::uint8_t> again = console.save_state();

            FUZZ_CHECK(console.load_state(again));
            FUZZ_CHECK(console.save_state() == again);
        }
    }
    FUZZ_CHECK(refused > 0 && accepted > 0);  // the damage reaches both ends
    return true;
}

}  // namespace
