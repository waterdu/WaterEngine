#pragma once

#include "audio_player.hpp"
#include "waterengine/lua_host.hpp"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string_view>

namespace desktop {

struct DirectorCameraCueState {
    float shake_intensity = 0.0f;
    float fov_delta_deg = 0.0f;
    int32_t remaining_ms = 0;

    void advance_ms(int32_t dt_ms) noexcept {
        if (remaining_ms <= 0) {
            shake_intensity = 0.0f;
            fov_delta_deg = 0.0f;
            remaining_ms = 0;
            return;
        }
        remaining_ms = std::max<int32_t>(0, remaining_ms - std::max<int32_t>(0, dt_ms));
        if (remaining_ms == 0) {
            shake_intensity = 0.0f;
            fov_delta_deg = 0.0f;
        }
    }
};

// Consumes buffered LuaHost audio & camera cues each frame and routes them
// to AudioPlayer and DirectorCameraCueState.
inline void consumeLuaDirectorCues(
    waterengine::script::LuaHost& host,
    AudioPlayer* audio,
    const std::function<bool(std::string_view, waterengine::audio::AudioCueId&)>& resolveCueId,
    DirectorCameraCueState& camState,
    uint32_t simTick) {
    if (audio && resolveCueId) {
        uint16_t seq = 0;
        for (const auto& cmd : host.audio_cues()) {
            waterengine::audio::AudioCueId id{};
            if (resolveCueId(cmd.cue_id, id)) {
                waterengine::audio::AudioEventKey key{};
                key.cue = id;
                key.tick = simTick;
                key.source_id = seq++;
                audio->trigger(key, cmd.volume);
            }
        }
    }
    host.clear_audio_cues();

    const auto& camCue = host.camera_cue();
    if (camCue.active && camCue.duration_ms > 0) {
        camState.shake_intensity = camCue.shake_intensity;
        camState.fov_delta_deg = camCue.fov_delta_deg;
        camState.remaining_ms = camCue.duration_ms;
    }
    host.clear_camera_cue();
}

} // namespace desktop
