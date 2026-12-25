/* The APU's mixer, the resampler that turns its per-cycle output into samples, and the filters. */
#include <apu.h>
#include <console.h>

#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#include "test_common.h"

namespace {

using qnes::Apu;
using qnes::Console;
using qnes::OutputFilter;
using qnes::Resampler;

bool near(double a, double b, double tolerance) {
    return std::fabs(a - b) <= tolerance;
}

/* The mixer */

/* The tables give exactly what the wiki's formulas do, for every level the channels can have. */
TEST(the_tabulated_mixer_is_the_formula_for_every_level) {
    for (unsigned pulses = 0; pulses <= 30; ++pulses) {
        const double pulse_out = pulses == 0 ? 0.0 : 95.88 / (8128.0 / pulses + 100.0);

        for (unsigned dmc = 0; dmc < 128; ++dmc) {
            for (unsigned noise = 0; noise < 16; ++noise) {
                for (unsigned triangle = 0; triangle < 16; ++triangle) {
                    const double sum = triangle / 8227.0 + noise / 12241.0 + dmc / 22638.0;
                    const double tnd_out = sum == 0.0 ? 0.0 : 159.79 / (1.0 / sum + 100.0);
                    const unsigned pulse_1 = pulses > 15 ? 15 : pulses;

                    CHECK(Apu::mix(pulse_1, pulses - pulse_1, triangle, noise, dmc) ==
                          static_cast<float>(pulse_out + tnd_out));
                }
            }
        }
    }
    return true;
}

TEST(silence_mixes_to_zero_and_a_group_of_zeros_is_zero_not_a_division) {
    CHECK(Apu::mix(0, 0, 0, 0, 0) == 0.0F);
    CHECK(near(Apu::mix(15, 0, 0, 0, 0), Apu::mix(0, 15, 0, 0, 0), 1e-9));
    CHECK(Apu::mix(0, 0, 0, 0, 0) == 0.0F && Apu::mix(0, 0, 1, 0, 0) > 0.0F);
    return true;
}

TEST(the_mixer_gives_the_wikis_levels_for_each_channel_alone_and_all_at_full) {
    CHECK(near(Apu::mix(15, 0, 0, 0, 0), 0.149377, 1e-5));
    CHECK(near(Apu::mix(15, 15, 0, 0, 0), 0.258483, 1e-5));
    CHECK(near(Apu::mix(0, 0, 15, 0, 0), 0.246412, 1e-5));
    CHECK(near(Apu::mix(0, 0, 0, 15, 0), 0.174431, 1e-5));
    CHECK(near(Apu::mix(0, 0, 0, 0, 127), 0.574264, 1e-5));
    CHECK(near(Apu::mix(15, 15, 15, 15, 127), 1.0, 1e-4));  // the page: 0.0 to 1.0
    return true;
}

TEST(the_pulse_channels_enter_as_their_sum_and_the_mix_is_not_linear) {
    CHECK(near(Apu::mix(7, 3, 0, 0, 0), Apu::mix(3, 7, 0, 0, 0), 1e-9));
    CHECK(near(Apu::mix(7, 3, 0, 0, 0), Apu::mix(5, 5, 0, 0, 0), 1e-9));
    CHECK(Apu::mix(15, 15, 0, 0, 0) < 2.0F * Apu::mix(15, 0, 0, 0, 0));
    return true;
}

TEST(the_two_groups_add) {
    CHECK(near(Apu::mix(9, 4, 7, 12, 90),
               Apu::mix(9, 4, 0, 0, 0) + Apu::mix(0, 0, 7, 12, 90), 1e-6));
    return true;
}

TEST(the_apus_mix_is_made_of_its_channels_levels) {
    Apu apu;

    CHECK(apu.mix() == Apu::mix(0, 0, 15, 0, 0));  // the triangle sits at 15 at power-on
    apu.write(0x4011, 0x7F);
    CHECK(apu.mix() == Apu::mix(0, 0, 15, 0, 127));
    apu.write(0x4015, 0x03);
    apu.write(0x4000, 0xBF);  // duty 2, halt, constant volume 15
    apu.write(0x4001, 0x08);
    apu.write(0x4002, 0x20);
    apu.write(0x4003, 0x08);
    apu.write(0x4004, 0xB7);  // the second at volume 7, so that the two cannot be mixed up
    apu.write(0x4005, 0x08);
    apu.write(0x4006, 0x20);
    apu.write(0x4007, 0x08);
    bool heard = false;

    for (unsigned i = 0; i < 400; ++i) {
        apu.tick();
        CHECK(apu.mix() == Apu::mix(apu.pulse(0).output(), apu.pulse(1).output(),
                                    apu.triangle().output(), apu.noise().output(),
                                    apu.dmc().output()));
        heard = heard || apu.pulse(0).output() != 0;
    }
    CHECK(heard);
    return true;
}

/* The resampler */

std::vector<float> run(Resampler& resampler, const std::vector<float>& input) {
    for (float value : input) {
        resampler.add(value);
    }
    return resampler.take();
}

TEST(a_sample_is_made_every_cpu_hz_over_sample_hz_cycles) {
    Resampler resampler;

    CHECK(!resampler.enabled());
    resampler.set_rate(100.0, 10.0);  // 10 cycles each
    CHECK(resampler.enabled());
    CHECK(run(resampler, std::vector<float>(95, 0.0F)).size() == 9);
    CHECK(run(resampler, std::vector<float>(5, 0.0F)).size() == 1);  // the 100th cycle
    resampler.set_rate(10.0, 4.0);  // 2.5 each
    CHECK(run(resampler, std::vector<float>(10, 0.0F)).size() == 4);
    resampler.set_rate(Apu::cpu_hz, 44100.0);
    const std::size_t n = run(resampler, std::vector<float>(1789773, 0.0F)).size();

    CHECK(n == 44100 || n == 44101 || n == 44099);
    return true;
}

TEST(a_sample_is_the_mean_of_its_cycles) {
    Resampler resampler;

    resampler.set_rate(100.0, 10.0);
    std::vector<float> input(20, 0.0F);

    for (unsigned i = 0; i < 4; ++i) {
        input[i] = 1.0F;       // the start of the first sample
        input[19 - i] = 0.5F;  // the end of the second
    }
    const auto samples = run(resampler, input);

    CHECK(samples.size() == 2);
    CHECK(near(samples[0], 0.4, 1e-6));
    CHECK(near(samples[1], 0.2, 1e-6));
    return true;
}

TEST(a_cycle_on_a_boundary_is_split_in_proportion) {
    Resampler resampler;

    resampler.set_rate(10.0, 4.0);  // 2.5 cycles per sample
    const auto samples = run(resampler, {1, 1, 1, 0, 0, 0, 0, 0, 0, 0});

    CHECK(samples.size() == 4);
    CHECK(near(samples[0], 1.0, 1e-6));  // two cycles and half of the third
    CHECK(near(samples[1], 0.2, 1e-6));  // the other half of it, over 2.5
    CHECK(near(samples[2], 0.0, 1e-6) && near(samples[3], 0.0, 1e-6));
    return true;
}

TEST(a_rate_of_zero_makes_nothing_and_setting_a_rate_forgets_the_partial_sample) {
    Resampler resampler;

    resampler.set_rate(100.0, 10.0);
    CHECK(run(resampler, std::vector<float>(5, 1.0F)).empty());
    resampler.set_rate(100.0, 10.0);  // the five cycles are forgotten
    const auto samples = run(resampler, std::vector<float>(10, 0.0F));

    CHECK(samples.size() == 1 && near(samples[0], 0.0, 1e-9));
    resampler.set_rate(100.0, 0.0);
    CHECK(!resampler.enabled());
    return true;
}

/* The filters */

TEST(a_step_passes_at_once_through_the_filters_with_their_gains) {
    OutputFilter filter;

    filter.set_rate(44100.0);
    CHECK(near(filter.process(1.0F), 0.9873395 * 0.6660725, 1e-5));
    return true;
}

TEST(setting_the_rate_again_starts_the_filters_afresh) {
    OutputFilter filter;

    filter.set_rate(44100.0);
    const float first = filter.process(1.0F);

    for (unsigned i = 0; i < 10; ++i) {
        (void)filter.process(1.0F);
    }
    filter.set_rate(44100.0);
    CHECK(filter.process(1.0F) == first);
    return true;
}

TEST(the_high_pass_removes_a_constant_level) {
    OutputFilter filter;

    filter.set_rate(44100.0);
    float last = 1.0F;

    for (unsigned i = 0; i < 44100; ++i) {
        last = filter.process(0.7F);
    }
    CHECK(std::fabs(last) < 1e-4F);
    return true;
}

TEST(the_low_pass_halves_the_highest_frequency_and_the_high_pass_leaves_it) {
    OutputFilter filter;

    filter.set_rate(44100.0);
    float peak = 0.0F;

    for (unsigned i = 0; i < 2000; ++i) {
        const float out = filter.process(i % 2 == 0 ? 1.0F : -1.0F);

        peak = i > 1000 ? std::max(peak, std::fabs(out)) : peak;
    }
    CHECK(peak > 0.45F && peak < 0.55F);  // about 0.496
    return true;
}

TEST(a_tone_well_inside_the_band_passes_nearly_whole) {
    OutputFilter filter;

    filter.set_rate(44100.0);
    float peak = 0.0F;

    for (unsigned i = 0; i < 4410; ++i) {
        const double phase = 6.283185307179586 * 1000.0 * i / 44100.0;
        const float out = filter.process(static_cast<float>(std::sin(phase)));

        peak = i > 2000 ? std::max(peak, std::fabs(out)) : peak;
    }
    CHECK(peak > 0.95F && peak < 1.05F);
    return true;
}

/* In the Apu and the console */

TEST(the_apu_makes_no_samples_until_asked_and_then_one_per_period) {
    Apu apu;

    for (unsigned i = 0; i < 1000; ++i) {
        apu.tick();
    }
    CHECK(apu.take_samples().empty());
    apu.set_sample_rate(44100);
    for (unsigned i = 0; i < 1789773; ++i) {
        apu.tick();
    }
    const auto samples = apu.take_samples();

    CHECK(samples.size() >= 44099 && samples.size() <= 44101);
    CHECK(apu.take_samples().empty());
    CHECK(std::fabs(samples.back()) < 1e-3F);  // the triangle's constant level is filtered out
    apu.write(0x4011, 0x7F);                   // but a change in it is heard
    for (unsigned i = 0; i < 1000; ++i) {
        apu.tick();
    }
    float loudest = 0.0F;

    for (float sample : apu.take_samples()) {
        loudest = std::max(loudest, sample);
    }
    CHECK(loudest > 0.3F);
    apu.set_sample_rate(0);
    for (unsigned i = 0; i < 1000; ++i) {
        apu.tick();
    }
    CHECK(apu.take_samples().empty());
    return true;
}

TEST(a_frame_of_the_console_makes_its_share_of_samples) {
    Console console(board({0x4C, 0x00, 0x80}));  // JMP *

    console.run_frame();  // the first, from power-on, is not a whole frame
    console.bus().apu().set_sample_rate(48000);
    console.run_frame();
    const auto samples = console.bus().apu().take_samples();
    const double expected = 29780.5 / (Apu::cpu_hz / 48000.0);  // a frame's CPU cycles

    CHECK(near(static_cast<double>(samples.size()), expected, 3.0));
    return true;
}

/* PAL: a frame is 33247.5 CPU cycles (the Cycle reference chart) at the PAL clock, 26.6017125 MHz / 16. */
TEST(a_pal_frame_of_the_console_makes_its_share_of_samples) {
    Console console(board({0x4C, 0x00, 0x80}), qnes::Region::pal);

    CHECK(console.bus().apu().clock_hz() == Apu::pal_cpu_hz);
    CHECK(near(Apu::pal_cpu_hz, 1662607.0, 0.1));
    console.run_frame();
    console.bus().apu().set_sample_rate(48000);
    console.run_frame();
    const auto samples = console.bus().apu().take_samples();
    const double expected = 33247.5 / (Apu::pal_cpu_hz / 48000.0);

    CHECK(near(static_cast<double>(samples.size()), expected, 3.0));
    return true;
}

}  // namespace
