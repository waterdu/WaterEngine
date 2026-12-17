#include "controls.hpp"
#include <iostream>

int main() {
    desktop::Controls controls;
    auto send = [&](SDL_EventType type) {
        SDL_Event event{};
        event.type = type;
        switch (type) {
        case SDL_EVENT_MOUSE_BUTTON_DOWN: event.button.button = SDL_BUTTON_LEFT; break;
        case SDL_EVENT_MOUSE_MOTION: event.motion.xrel = 25; break;
        case SDL_EVENT_MOUSE_WHEEL: event.wheel.y = 1; break;
        case SDL_EVENT_KEY_DOWN: event.key.key = SDLK_RIGHT; break;
        }
        controls.handle(event);
    };
    const auto initial = controls.orbit;
    send(SDL_EVENT_MOUSE_BUTTON_DOWN);
    send(SDL_EVENT_MOUSE_MOTION);
    send(SDL_EVENT_MOUSE_WHEEL);
    if (controls.orbit.yaw >= initial.yaw || controls.orbit.zoom <= initial.zoom) {
        std::cerr << "drag or wheel ignored\n";
        return 1;
    }
    for (auto interruption : {SDL_EVENT_WINDOW_FOCUS_LOST, SDL_EVENT_WINDOW_MINIMIZED}) {
        send(SDL_EVENT_MOUSE_BUTTON_DOWN);
        send(SDL_EVENT_KEY_DOWN);
        const auto before = controls.orbit.yaw;
        controls.update(0.01f);
        if (controls.orbit.yaw <= before) return 2;
        const auto paused = controls.orbit.yaw;
        send(interruption);
        send(SDL_EVENT_MOUSE_BUTTON_DOWN);
        send(SDL_EVENT_KEY_DOWN);
        send(SDL_EVENT_WINDOW_RESTORED);
        send(SDL_EVENT_WINDOW_FOCUS_GAINED);
        send(SDL_EVENT_MOUSE_MOTION);
        controls.update(0.01f);
        if (controls.orbit.yaw != paused) {
            std::cerr << "stuck input after SDL event " << interruption << '\n';
            return 3;
        }
    }
    send(SDL_EVENT_WINDOW_CLOSE_REQUESTED);
    return controls.quit ? 0 : 4;
}
