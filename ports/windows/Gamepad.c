#include <SDL3/SDL.h>

// Keep the values in sync with PadInput in MenuGamepad.cs.
enum {
    UP = 1, DOWN = 2, LEFT = 4, RIGHT = 8,
    CONFIRM = 16, BACK = 32, PREVIOUS = 64, NEXT = 128
};

static SDL_Gamepad *pad;

__declspec(dllexport) int start_gamepads(void)
{
    // WPF owns the launcher window and enables polling only while focused.
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) return 0;
    SDL_SetGamepadEventsEnabled(false);
    SDL_SetJoystickEventsEnabled(false);
    return 1;
}

__declspec(dllexport) void stop_gamepads(void)
{
    if (pad) SDL_CloseGamepad(pad);
    pad = NULL;
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
}

__declspec(dllexport) int read_gamepad(void)
{
    SDL_UpdateGamepads();
    if (pad && !SDL_GamepadConnected(pad)) {
        SDL_CloseGamepad(pad);
        pad = NULL;
    }
    if (!pad) {
        int count = 0;
        SDL_JoystickID *ids = SDL_GetGamepads(&count);
        for (int i = 0; i < count && !pad; ++i) pad = SDL_OpenGamepad(ids[i]);
        SDL_free(ids);
        if (!pad) return -1;
    }

    Sint16 x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX);
    Sint16 y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
    int input = 0;
    if (y < -16000 || SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_UP)) input |= UP;
    if (y > 16000 || SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_DOWN)) input |= DOWN;
    if (x < -16000 || SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_LEFT)) input |= LEFT;
    if (x > 16000 || SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) input |= RIGHT;
    if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_SOUTH)) input |= CONFIRM;
    if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_EAST)) input |= BACK;
    if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER)) input |= PREVIOUS;
    if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)) input |= NEXT;
    return input;
}
