#ifndef QNES_CONTROLLER_H
#define QNES_CONTROLLER_H

#include <state.h>

#include <cstdint>

namespace qnes {

/* The buttons of a standard controller, as the bits of the byte set_buttons takes; a bit is the
 * button's position in the serial reads. */
namespace button {
constexpr std::uint8_t a = 0x01;
constexpr std::uint8_t b = 0x02;
constexpr std::uint8_t select = 0x04;
constexpr std::uint8_t start = 0x08;
constexpr std::uint8_t up = 0x10;
constexpr std::uint8_t down = 0x20;
constexpr std::uint8_t left = 0x40;
constexpr std::uint8_t right = 0x80;
}  // namespace button

/*
 * A standard controller's shift register (https://www.nesdev.org/wiki/Standard_controller). The
 * caller says which buttons are down; while the strobe is high the register follows them, and when
 * it goes low the register holds that state and each read gives out one button, A first. After the
 * eighth read an official controller gives 1.
 */
class Controller {
public:
    /* The buttons now held down, as a mask of button:: bits. */
    void set_buttons(std::uint8_t buttons) { buttons_ = buttons; }

    /* The strobe line, bit 0 of a write to $4016. */
    void set_strobe(bool strobe) {
        strobe_ = strobe;
        if (strobe_) {
            shift_ = buttons_;
        }
    }

    /* A read of the port: the next bit (0 or 1), which is bit 0 of the value the CPU sees. */
    std::uint8_t read() {
        if (strobe_) {
            shift_ = buttons_;  // still loading, so a read shifts nothing and gives A
            return shift_ & 1;
        }
        const std::uint8_t bit = shift_ & 1;

        shift_ = static_cast<std::uint8_t>((shift_ >> 1) | 0x80);  // 1s come in behind
        return bit;
    }

    /* Saves or loads the shift register and the strobe; the buttons held are the host's. */
    void state(StateIo& io) {
        io.value(shift_);
        io.value(strobe_);
    }

private:
    std::uint8_t buttons_ = 0;
    std::uint8_t shift_ = 0;
    bool strobe_ = false;
};

}  // namespace qnes

#endif
