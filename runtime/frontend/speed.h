#ifndef FRONTEND_SPEED_H
#define FRONTEND_SPEED_H

#include "settings.h"
#include <SDL3/SDL.h>
#include <array>
#include <cstdint>

namespace frontend {

class SpeedControls {
public:
    static constexpr std::array<unsigned, 3> multipliers{2, 4, 8};

    void resolve(const Settings &settings) {
        static constexpr const char *names[]{"speed_2", "speed_4", "speed_8"};
        singles_ = 0;
        uses_back_ = false;
        for (size_t i = 0; i < multipliers.size(); ++i) {
            const auto &key = settings.keys.at(names[i]);
            keys_[i] = SDL_GetScancodeFromName(key.c_str());
            if (keys_[i] == SDL_SCANCODE_F1 || keys_[i] == SDL_SCANCODE_F11 ||
                keys_[i] == SDL_SCANCODE_TAB || keys_[i] == SDL_SCANCODE_ESCAPE)
                keys_[i] = SDL_SCANCODE_UNKNOWN;
            const auto &pad = settings.pad.at(names[i]);
            const bool chord = pad.starts_with("back+");
            const uint32_t button = bit(SDL_GetGamepadButtonFromString(pad.c_str() + (chord ? 5 : 0)));
            triggers_[i] = {button, button && chord ? back : 0};
            if (button && chord) uses_back_ = true;
            else singles_ |= button;
        }
    }

    unsigned keyboard(SDL_Scancode key) const {
        if (key == SDL_SCANCODE_UNKNOWN) return 0;
        for (size_t i = 0; i < keys_.size(); ++i)
            if (keys_[i] == key) return multipliers[i];
        return 0;
    }

    unsigned gamepad(SDL_Gamepad *pad, bool active) {
        const SDL_JoystickID device = pad ? SDL_GetGamepadID(pad) : 0;
        uint32_t held = 0;
        if (device)
            for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; ++i)
                if (SDL_GetGamepadButton(pad, SDL_GamepadButton(i))) held |= bit(SDL_GamepadButton(i));
        return update(device, held, active, SDL_GetTicks());
    }

    // Apply button events in order so a complete tap or speed chord between
    // two polls takes the same path as a held button.
    unsigned event(const SDL_GamepadButtonEvent &e, bool active) {
        const auto mask = bit(SDL_GamepadButton(e.button));
        uint32_t held = e.which == device_ ? previous_ : 0;
        return update(e.which, e.down ? held | mask : held & ~mask, active, SDL_GetTicks());
    }

    bool game_button(SDL_GamepadButton button) const { return (buttons_ & bit(button)) != 0; }

private:
    unsigned update(SDL_JoystickID device, uint32_t held, bool active, uint64_t now) {
        if (!device || device != device_ || !active) {
            device_ = device;
            previous_ = held;
            blocked_ = 0;
            back_since_ = now;
            chord_used_ = !active;
            buttons_ = active ? held & ~singles_ : 0;
            if (uses_back_) buttons_ &= ~back;
            return 0;
        }

        const uint32_t pressed = held & ~previous_;
        const bool released_back = (previous_ & back) && !(held & back);
        previous_ = held;
        blocked_ &= held;
        if (pressed & back) {
            back_since_ = now;
            chord_used_ = false;
        }

        unsigned speed = 0;
        for (size_t i = 0; i < triggers_.size(); ++i) {
            const auto trigger = triggers_[i];
            if (!(pressed & trigger.button) || (held & trigger.modifier) != trigger.modifier) continue;
            blocked_ |= trigger.button | trigger.modifier;
            if (trigger.modifier) chord_used_ = true;
            speed = multipliers[i];
            break;
        }

        const bool sent_back = (buttons_ & back) != 0;
        buttons_ = held & ~(blocked_ | singles_);
        // Give a chord a short head start over a plain Select press. Deliver a
        // standalone tap on release so quick taps still reach the game.
        if (uses_back_) {
            constexpr uint64_t chord_grace_ms = 140;
            if ((held & back) && now - back_since_ < chord_grace_ms) buttons_ &= ~back;
            if (released_back && !chord_used_ && !sent_back) buttons_ |= back;
        }
        return speed;
    }

    static_assert(SDL_GAMEPAD_BUTTON_COUNT <= 32);
    static constexpr uint32_t back = uint32_t{1} << SDL_GAMEPAD_BUTTON_BACK;
    static uint32_t bit(SDL_GamepadButton button) {
        return button >= 0 && button < SDL_GAMEPAD_BUTTON_COUNT ? uint32_t{1} << button : 0;
    }
    struct Trigger { uint32_t button = 0, modifier = 0; };
    std::array<SDL_Scancode, 3> keys_{};
    std::array<Trigger, 3> triggers_{};
    SDL_JoystickID device_ = 0;
    uint32_t previous_ = 0, blocked_ = 0, singles_ = 0, buttons_ = 0;
    uint64_t back_since_ = 0;
    bool uses_back_ = false, chord_used_ = false;
};

} // namespace frontend

#endif
