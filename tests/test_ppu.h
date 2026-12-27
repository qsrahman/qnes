#ifndef TEST_PPU_H
#define TEST_PPU_H

#include <ppu.h>

#include <cstdint>
#include <vector>

struct Edge {
    std::uint64_t dots;  // the dots run, counting the tick that did it
    unsigned scanline;
    unsigned dot;
};

/* Runs `frames` frames' worth of dots and records where the vblank flag rose and fell, and where
 * the beam wrapped to the top of the picture. */
struct Trace {
    std::vector<Edge> rises, falls, wraps;
};

inline Trace run(qnes::Ppu& ppu, std::uint64_t dots) {
    Trace trace;
    bool vblank = ppu.vblank();
    unsigned previous_line = ppu.scanline();

    for (std::uint64_t i = 0; i < dots; ++i) {
        ppu.tick();
        const Edge now{ppu.dots(), ppu.scanline(), ppu.dot()};

        if (ppu.vblank() && !vblank) {
            trace.rises.push_back(now);
        } else if (!ppu.vblank() && vblank) {
            trace.falls.push_back(now);
        }
        if (now.scanline == 0 && previous_line != 0) {
            trace.wraps.push_back(now);
        }
        vblank = ppu.vblank();
        previous_line = now.scanline;
    }
    return trace;
}

/* Moves a fresh PPU to the given position with rendering off. */
inline qnes::Ppu at(unsigned scanline, unsigned dot) {
    qnes::Ppu ppu;

    ppu.end_write_ignore();
    for (unsigned i = 0; i < scanline * qnes::Ppu::dots_per_line + dot; ++i) {
        ppu.tick();
    }
    return ppu;
}

/* Writes the two bytes of $2006 and so sets v (and t). */
inline void set_address(qnes::Ppu& ppu, std::uint16_t address) {
    ppu.write_register(6, static_cast<std::uint8_t>(address >> 8));
    ppu.write_register(6, static_cast<std::uint8_t>(address & 0xFF));
}

/* A repeatable stream of bytes, so a scene needs no data files. */
class Noise {
public:
    explicit Noise(std::uint32_t seed) : state_(seed) {}
    std::uint8_t next() {
        state_ = state_ * 1664525U + 1013904223U;
        return static_cast<std::uint8_t>(state_ >> 24);
    }

private:
    std::uint32_t state_;
};

#endif
