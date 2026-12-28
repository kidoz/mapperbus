#pragma once

#include <SDL3/SDL.h>

namespace mapperbus::frontend {

// NodalKit owns the UI loop. Pump SDL on the main thread so Linux udev can
// discover receivers that change USB identity when a controller wakes up.
// Event watches have already seen these events. We read buttons from handles.
inline void pump_gamepad_events() {
    SDL_PumpEvents();
    SDL_FlushEvents(SDL_EVENT_JOYSTICK_AXIS_MOTION, SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED);
}

} // namespace mapperbus::frontend
