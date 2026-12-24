/* The frontend's keys-to-buttons table (frontend/keypad.h), and keys reaching a program. */
#include <console.h>
#include <controller.h>
#include <keypad.h>

#include <cstdint>
#include <memory>
#include <vector>

#include "test_common.h"

namespace {

using qnes::Keypad;
namespace button = qnes::button;

constexpr int key_x = 'X';
constexpr int key_z = 'Z';
constexpr int key_enter = 13;
constexpr int key_return = 370;  // a second key for the same button
constexpr int key_other = 'Q';

Keypad make() {
    return Keypad({{key_x, button::a},
                   {key_z, button::b},
                   {key_enter, button::start},
                   {key_return, button::start}});
}

TEST(a_key_is_its_button_while_it_is_down) {
    Keypad keypad = make();

    CHECK(keypad.buttons() == 0);
    CHECK(keypad.key_down(key_x));
    CHECK(keypad.buttons() == button::a);
    CHECK(keypad.key_down(key_z));
    CHECK(keypad.buttons() == (button::a | button::b));
    CHECK(keypad.key_up(key_x));
    CHECK(keypad.buttons() == button::b);
    CHECK(keypad.key_up(key_z));
    CHECK(keypad.buttons() == 0);
    return true;
}

TEST(a_tap_shorter_than_a_frame_is_still_seen_once) {
    Keypad keypad = make();

    keypad.key_down(key_x);
    keypad.key_up(key_x);
    CHECK(keypad.buttons() == 0);
    CHECK(keypad.sample() == button::a);  // pressed and released between two frames
    CHECK(keypad.sample() == 0);          // and only that frame
    keypad.key_down(key_z);
    CHECK(keypad.sample() == button::b && keypad.sample() == button::b);  // held: every frame
    return true;
}

TEST(a_key_that_is_not_bound_is_not_taken) {
    Keypad keypad = make();

    CHECK(!keypad.key_down(key_other));
    CHECK(keypad.buttons() == 0);
    CHECK(!keypad.key_up(key_other));
    return true;
}

TEST(auto_repeat_does_not_stack_and_one_release_lets_go) {
    Keypad keypad = make();

    CHECK(keypad.key_down(key_x) && keypad.key_down(key_x) && keypad.key_down(key_x));
    CHECK(keypad.buttons() == button::a);
    CHECK(keypad.key_up(key_x));
    CHECK(keypad.buttons() == 0);
    return true;
}

TEST(a_button_with_two_keys_is_held_while_either_is) {
    Keypad keypad = make();

    CHECK(keypad.key_down(key_enter) && keypad.key_down(key_return));
    CHECK(keypad.key_up(key_enter));
    CHECK(keypad.buttons() == button::start);
    CHECK(keypad.key_up(key_return));
    CHECK(keypad.buttons() == 0);
    return true;
}

TEST(releasing_all_lets_go_of_every_key) {
    Keypad keypad = make();

    CHECK(keypad.key_down(key_x) && keypad.key_down(key_z) && keypad.key_down(key_enter));
    keypad.release_all();
    CHECK(keypad.buttons() == 0);
    return true;
}

/* The gate: keys go through the keypad to the controller, as the frontend does before each frame,
 * and a program reads them back. */
TEST(keys_drive_the_controller_state_a_program_reads_back) {
    // strobe, eight reads of $4016 into $00 (LSR; ROR), then JMP *.
    const std::vector<std::uint8_t> program = {
        0xA9, 0x01, 0x8D, 0x16, 0x40, 0xA9, 0x00, 0x8D, 0x16, 0x40, 0xA2, 0x08,  // strobe, X = 8
        0xAD, 0x16, 0x40, 0x4A, 0x66, 0x00, 0xCA, 0xD0, 0xF7,                    // read loop
        0x4C, 0x15, 0x80,                                                        // JMP *
    };
    auto nrom = board(program);

    CHECK(nrom != nullptr);
    qnes::Console console(std::move(nrom));
    Keypad keypad = make();

    keypad.key_down(key_x);
    keypad.key_down(key_enter);
    console.controller(0).set_buttons(keypad.buttons());
    for (unsigned i = 0; i < 400; ++i) {
        (void)console.tick();
    }
    CHECK(console.bus().peek(0x0000) == (button::a | button::start));
    return true;
}

}  // namespace
