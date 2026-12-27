#ifndef FRONTEND_INPUT_H
#define FRONTEND_INPUT_H

#include "runtime/services.h"
#include "settings.h"
#include <SDL3/SDL.h>
#include <cmath>
#include <iterator>

namespace frontend {

// Keep the most recent D-pad direction on each axis for a quick reversal.
inline void add_press(uint32_t &pending, uint32_t buttons) {
    if (buttons & 0x30) pending &= ~0x30u;
    if (buttons & 0xc0) pending &= ~0xc0u;
    pending |= buttons;
}

struct Bindings {
    SDL_Scancode keys[std::size(BUTTONS)];
    SDL_GamepadButton pad[std::size(BUTTONS)];

    void resolve(const Settings &s) {
        for (size_t i = 0; i < std::size(BUTTONS); i++) {
            auto k = s.keys.find(BUTTONS[i].name);
            keys[i] = k == s.keys.end() ? SDL_SCANCODE_UNKNOWN : SDL_GetScancodeFromName(k->second.c_str());
            auto p = s.pad.find(BUTTONS[i].name);
            pad[i] = p == s.pad.end() ? SDL_GAMEPAD_BUTTON_INVALID : SDL_GetGamepadButtonFromString(p->second.c_str());
        }
    }

    // Keep a down edge even if SDL reports its release in the same pump.
    void press(runtime::Input &edges, SDL_Scancode key, SDL_GamepadButton button) const {
        for (size_t i = 0; i < std::size(BUTTONS); ++i) {
            if ((key == SDL_SCANCODE_UNKNOWN || keys[i] != key) &&
                (button == SDL_GAMEPAD_BUTTON_INVALID || pad[i] != button)) continue;
            if (BUTTONS[i].bit) add_press(edges.buttons, BUTTONS[i].bit);
            else if (i < 14) edges.circle_y = i == 12 ? 1.f : -1.f;
            else edges.circle_x = i == 15 ? 1.f : -1.f;
        }
    }
};

// The window can poll many times per guest refresh. Keep the latest state
// and any presses the HID reader hasn't seen yet, never a queue of old states.
// The caller holds input_lock for both publish() and take().
class InputLatch {
public:
    void publish(const runtime::Input &now, const runtime::Input &edges = {}) {
        add_press(pending_.buttons, edges.buttons);
        add_press(pending_.buttons, now.buttons & ~held_.buttons);
        axis(pending_.circle_x, held_.circle_x, now.circle_x, edges.circle_x);
        axis(pending_.circle_y, held_.circle_y, now.circle_y, edges.circle_y);
        held_ = now;
    }

    runtime::Input take() {
        auto out = held_;
        out.buttons |= pending_.buttons;
        if (pending_.circle_x && std::abs(out.circle_x) < .15f) out.circle_x = pending_.circle_x;
        if (pending_.circle_y && std::abs(out.circle_y) < .15f) out.circle_y = pending_.circle_y;
        pending_ = {};
        return out;
    }

private:
    static void axis(float &pending, float before, float now, float edge) {
        if (edge) pending = edge;
        if (std::abs(now) > .5f && (std::abs(before) <= .5f || before * now < 0)) pending = now;
    }

    runtime::Input held_, pending_;
};

} // namespace frontend
#endif
