#pragma once

#include <SDL3/SDL_events.h>
#include <algorithm>

namespace desktop {

struct Orbit {
    float yaw = 0.38f;
    float pitch = 0.34f;
    float zoom = 1.0f;
};

struct Controls {
    Orbit orbit;
    bool quit = false;
    bool minimized = false;
    bool focused = true;
    bool dragging = false;
    bool left = false, right = false;

    void handle(const SDL_Event& event) {
        switch (event.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            quit = true;
            return;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            focused = false;
            break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            focused = true;
            break;
        case SDL_EVENT_WINDOW_MINIMIZED:
            minimized = true;
            break;
        case SDL_EVENT_WINDOW_RESTORED:
            minimized = false;
            break;
        }
        if (!focused || minimized) {
            dragging = left = right = false;
            return;
        }
        switch (event.type) {
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: {
            const bool down = event.type == SDL_EVENT_KEY_DOWN;
            if (event.key.repeat) break;
            switch (event.key.key) {
            case SDLK_ESCAPE: if (down) quit = true; break;
            case SDLK_LEFT: left = down; break;
            case SDLK_RIGHT: right = down; break;
            case SDLK_R: if (down) orbit = {}; break;
            }
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (event.button.button == SDL_BUTTON_LEFT)
                dragging = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
            break;
        case SDL_EVENT_MOUSE_MOTION:
            if (dragging) {
                orbit.yaw -= event.motion.xrel * 0.009f;
                orbit.pitch = std::clamp(orbit.pitch + event.motion.yrel * 0.006f, 0.05f, 1.35f);
            }
            break;
        case SDL_EVENT_MOUSE_WHEEL: {
            const float steps = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED
                    ? -event.wheel.y : event.wheel.y;
            orbit.zoom = std::clamp(orbit.zoom + steps * 0.08f, 0.55f, 1.65f);
            break;
        }
        }
    }

    void update(float seconds) {
        orbit.yaw += (right - left) * std::min(seconds, 0.05f) * 1.6f;
    }
};

} // namespace desktop
