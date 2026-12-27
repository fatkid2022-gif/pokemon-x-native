// Simulate different SDL polling and HID sampling rates without a window or a game.
#include "input.h"
#include "speed.h"

#include <cstdio>

using runtime::Input;

int main() {
    int failures = 0;
    auto check = [&](bool ok, const char *what) {
        if (!ok) {
            std::fprintf(stderr, "input: %s\n", what);
            ++failures;
        }
    };

    frontend::InputLatch latch;
    latch.publish(Input{1});
    latch.publish({});
    latch.publish(Input{2});
    check(latch.take().buttons == 3, "tap and held button both reach the next HID read");
    check(latch.take().buttons == 2, "tap expires, hold persists");
    latch.publish(Input{2});
    latch.publish({});
    check(latch.take().buttons == 0, "a held button does not stick for an extra blank");
    latch.publish(Input{32, -1, 0});
    latch.publish(Input{16, .8f, 0});
    latch.publish({});
    auto reversal = latch.take();
    check(reversal.buttons == 16 && reversal.circle_x == .8f, "latest direction wins");
    check(latch.take().circle_x == 0, "stick flick expires");
    latch.publish(Input{0, .1f, -.3f});
    check(latch.take().circle_x == .1f, "preserve small analog values");
    latch.publish(Input{0, .6f, .8f});
    latch.take();
    latch.publish({});
    check(latch.take().circle_y == 0, "stick returns to neutral immediately");
    latch.publish(Input{1});
    latch = {};
    check(latch.take().buttons == 0, "focus loss clears unsampled taps");

    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    frontend::Settings settings;
    settings.keys["a"] = "D";
    frontend::Bindings bindings;
    bindings.resolve(settings);
    Input edges;
    bindings.press(edges, SDL_SCANCODE_X, SDL_GAMEPAD_BUTTON_INVALID);
    check(!edges.buttons, "old keyboard mapping is inactive");
    bindings.press(edges, SDL_SCANCODE_D, SDL_GAMEPAD_BUTTON_INVALID);
    bindings.press(edges, SDL_SCANCODE_I, SDL_GAMEPAD_BUTTON_INVALID);
    bindings.press(edges, SDL_SCANCODE_LEFT, SDL_GAMEPAD_BUTTON_INVALID);
    bindings.press(edges, SDL_SCANCODE_RIGHT, SDL_GAMEPAD_BUTTON_INVALID);
    bindings.press(edges, SDL_SCANCODE_UNKNOWN, SDL_GAMEPAD_BUTTON_SOUTH);
    latch.publish({}, edges);
    const Input both = latch.take();
    check(both.buttons == (1 | 2 | 16) && both.circle_y == 1, "same-pump keyboard and controller taps");
    check(!latch.take().buttons, "no repeat after short taps");

    frontend::SpeedControls speed;
    speed.resolve(settings);
    check(speed.keyboard(SDL_SCANCODE_F6) == 2 && !speed.keyboard(SDL_SCANCODE_D), "keyboard shortcuts");
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    const auto id = SDL_AttachVirtualJoystick(&desc);
    auto *pad = SDL_OpenGamepad(id);
    if (!pad) {
        std::fprintf(stderr, "virtual pad: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    speed.gamepad(pad, true);
    auto button = [&](SDL_GamepadButton b, bool down, bool active = true) {
        SDL_GamepadButtonEvent e{};
        e.which = id;
        e.button = uint8_t(b);
        e.down = down;
        return speed.event(e, active);
    };
    constexpr auto back = SDL_GAMEPAD_BUTTON_BACK, x = SDL_GAMEPAD_BUTTON_WEST;
    button(back, true);
    check(!speed.game_button(back), "reserve Select for a shortcut");
    check(button(x, true) == 2 && !speed.game_button(x), "Select+X changes speed without a game press");
    check(button(x, true) == 0, "no repeat for held shortcut");
    button(x, false);
    button(back, false);
    check(!speed.game_button(back), "no stray Select on chord release");
    button(back, true);
    button(back, false);
    check(speed.game_button(back), "standalone Select tap is delivered");
    speed.gamepad(pad, true);
    check(!speed.game_button(back), "no synthetic hold after Select");
    button(x, true, false);
    check(!speed.game_button(x), "overlay consumes button");
    button(x, false);
    auto *stick = SDL_GetGamepadJoystick(pad);
    SDL_SetJoystickVirtualButton(stick, SDL_GAMEPAD_BUTTON_SOUTH, true);
    SDL_UpdateGamepads();
    speed.gamepad(pad, true);
    check(speed.game_button(SDL_GAMEPAD_BUTTON_SOUTH), "connected virtual pad");
    speed.gamepad(nullptr, false);
    check(!speed.game_button(SDL_GAMEPAD_BUTTON_SOUTH), "disconnect clears buttons");
    SDL_CloseGamepad(pad);
    SDL_DetachVirtualJoystick(id);
    SDL_Quit();
    return failures ? 1 : 0;
}
