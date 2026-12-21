#pragma once
#include "waterengine/runner/match_direct.h"

#include <string_view>
#include <optional>
#include <array>

namespace waterengine::runner {
class NativeMatch {
public:
    NativeMatch(std::string_view id, const we_match_setup_v1& setup, std::string_view recipe = {},
                const we_match_launch_v1* launch = nullptr,
                const we_match_direct_options_v1* direct = nullptr,
                const we_match_peer_relay_options_v1* relay = nullptr);
    ~NativeMatch();
    NativeMatch(const NativeMatch&) = delete;
    NativeMatch& operator=(const NativeMatch&) = delete;

    const we_match_frame_v1& frame() const noexcept { return frame_; }
    const std::optional<std::array<uint32_t,2>>& buttons() const noexcept { return buttons_; }
    std::optional<we_match_visual_v1> visual() const noexcept;
    std::optional<we_match_clock_v1> clock() const noexcept;
    std::optional<we_match_presentation_v2> presentation() const noexcept;
    std::optional<we_match_motion_v1> motion() const noexcept;
    std::optional<we_match_melee_v1> melee() const noexcept;
    std::optional<we_match_combat_hud_v1> combat_hud() const noexcept;
    std::optional<we_match_projectiles_v2> projectiles() const noexcept;
    std::optional<we_match_direct_status_v1> direct() const noexcept;
    std::optional<we_match_direct_startup_v1> direct_startup() const noexcept;
    void step(const we_match_input_v1& p1, const we_match_input_v1* p2 = nullptr);
    void restart();

private:
    void close() noexcept;
    void* library_ = nullptr;
    const we_match_module_v1* api_ = nullptr;
    void* state_ = nullptr;
    we_match_frame_v1 frame_{};
    we_match_read_visual_v1 visual_reader_ = nullptr;
    we_match_read_clock_v1 clock_reader_ = nullptr;
    we_match_read_presentation_v2 presentation_reader_ = nullptr;
    we_match_read_motion_v1 motion_reader_ = nullptr;
    we_match_read_melee_v1 melee_reader_ = nullptr;
    we_match_read_combat_hud_v1 combat_hud_reader_ = nullptr;
    we_match_read_projectiles_v1 projectile_reader_ = nullptr;
    we_match_read_projectiles_v2 projectile_reader_v2_ = nullptr;
    we_match_read_direct_v1 direct_reader_ = nullptr;
    we_match_read_direct_startup_v1 direct_startup_reader_ = nullptr;
    std::optional<std::array<uint32_t,2>> buttons_;
};
} // namespace waterengine::runner
