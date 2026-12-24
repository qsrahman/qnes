#ifndef QNES_FRONTEND_KEYPAD_H
#define QNES_FRONTEND_KEYPAD_H

#include <algorithm>
#include <cstdint>
#include <set>
#include <utility>
#include <vector>

namespace qnes {

/*
 * Which keys are down, and the controller buttons they make. The keys are whatever integers the
 * windowing code uses, so this knows nothing of wxWidgets; the frontend gives it a binding of each
 * key to a button:: bit and tells it about key-down and key-up events. A button is held while any
 * key bound to it is.
 */
class Keypad {
public:
    struct Binding {
        int key;
        std::uint8_t button;
    };

    explicit Keypad(std::vector<Binding> bindings) : bindings_(std::move(bindings)) {}

    /* A key went down (or repeated). Returns whether it is bound, for the caller to know whether
     * to let the event go on to others. */
    bool key_down(int key) {
        if (!is_bound(key)) {
            return false;
        }
        down_.insert(key);
        for (const Binding& binding : bindings_) {
            if (binding.key == key) {
                tapped_ = static_cast<std::uint8_t>(tapped_ | binding.button);
            }
        }
        return true;
    }

    bool key_up(int key) {
        down_.erase(key);
        return is_bound(key);
    }

    /* For when the window loses the keyboard and the key-ups will never come. */
    void release_all() { down_.clear(); }

    /* The buttons held now, as a mask of button:: bits. */
    std::uint8_t buttons() const {
        std::uint8_t mask = 0;

        for (const Binding& binding : bindings_) {
            if (down_.count(binding.key) != 0) {
                mask = static_cast<std::uint8_t>(mask | binding.button);
            }
        }
        return mask;
    }

    /* The buttons for one frame: those held now, and any pressed and let go since the last call,
     * which a tap shorter than the frame would otherwise lose. */
    std::uint8_t sample() {
        const std::uint8_t mask = static_cast<std::uint8_t>(buttons() | tapped_);

        tapped_ = 0;
        return mask;
    }

private:
    bool is_bound(int key) const {
        return std::any_of(bindings_.begin(), bindings_.end(),
                           [key](const Binding& binding) { return binding.key == key; });
    }

    std::vector<Binding> bindings_;
    std::set<int> down_;
    std::uint8_t tapped_ = 0;
};

}  // namespace qnes

#endif
