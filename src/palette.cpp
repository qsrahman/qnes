#include <palette.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace qnes {

namespace {

/* The signal's terminated voltages by luma (columns $0x-$3x), as the wiki lists them, and the
 * same with the emphasis attenuating them. */
constexpr double low_level[4] = {0.228, 0.312, 0.552, 0.880};
constexpr double high_level[4] = {0.616, 0.840, 1.100, 1.100};
constexpr double attenuated_low_level[4] = {0.192, 0.256, 0.448, 0.712};
constexpr double attenuated_high_level[4] = {0.500, 0.676, 0.896, 0.896};
constexpr double black = 0.312;
constexpr double white = 1.100;
constexpr double saturation = 2.0;
constexpr double pi = 3.14159265358979323846;

/* Whether the square wave of hue c is high at sample p of the 12. */
bool in_color_phase(unsigned c, unsigned p) { return (c + p) % 12 < 6; }

std::uint8_t channel(double value) {
    return static_cast<std::uint8_t>(std::lround(255 * std::clamp(value, 0.0, 1.0)));
}

std::uint32_t make(unsigned entry) {
    const unsigned luma = (entry >> 4) & 3;
    const unsigned hue = entry & 15;
    const unsigned emphasis = entry >> 6;
    double y = 0;
    double u = 0;
    double v = 0;

    for (unsigned p = 0; p < 12; ++p) {
        /* Emphasis darkens the samples where the wave of its color is high; the bits are red, green
         * and blue, with the waves of $C, $4 and $8. Columns $E and $F, which are the flat level
         * of $1D whatever they are given, do not change. */
        const bool attenuated = ((emphasis & 1) != 0 && in_color_phase(0xC, p)) ||
                                ((emphasis & 2) != 0 && in_color_phase(0x4, p)) ||
                                ((emphasis & 4) != 0 && in_color_phase(0x8, p));
        const double low = attenuated ? attenuated_low_level[luma] : low_level[luma];
        const double high = attenuated ? attenuated_high_level[luma] : high_level[luma];
        double signal = black;  // $xE and $xF: the level of $1D

        if (hue == 0) {
            signal = high;
        } else if (hue == 13) {
            signal = low;
        } else if (hue < 13) {
            signal = in_color_phase(hue, p) ? high : low;
        }
        const double level = (signal - black) / (white - black);
        const double angle = pi * (p + 3 - 0.5) / 6;

        y += level / 12;
        u += level * std::sin(angle) * saturation / 12;
        v += level * std::cos(angle) * saturation / 12;
    }
    const unsigned r = channel(y + 1.139883 * v);
    const unsigned g = channel(y - 0.394642 * u - 0.580622 * v);
    const unsigned b = channel(y + 2.032062 * u);

    return (r << 16) | (g << 8) | b;
}

}  // namespace

std::uint32_t rgb(unsigned entry) {
    static const std::array<std::uint32_t, 512> table = [] {
        std::array<std::uint32_t, 512> made{};

        for (unsigned i = 0; i < made.size(); ++i) {
            made[i] = make(i);
        }
        return made;
    }();

    return table[entry & 511];
}

}  // namespace qnes
